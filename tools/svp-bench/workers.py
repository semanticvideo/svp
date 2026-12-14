"""Use the builder's worker discovery and isolated SSH scratch for task reruns."""
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from ipaddress import ip_address
import json
from pathlib import Path
import shlex
import subprocess
import tarfile
import tempfile

from common import command, native, require

# Bound the time to skip an unreachable paired Mac. Keepalive detects a lost
# session independently of task duration; the benchmark imposes no run budget.
SSH_CONNECT_SECONDS = 5
SSH_KEEPALIVE_SECONDS = 15
SSH_MISSED_KEEPALIVES = 3
# A workers list/status query forms one session to read host facts.
DISCOVERY_SESSIONS = 1
# TaskSpec estimates RSS in MiB; HELLO capacity is measured in bytes.
BYTES_PER_MIB = 1024 * 1024

PROBE = r"""
set -eu
sw_vers -buildVersion
ps -axo ucomm=,args= | awk '
    $1 ~ /(^|\/)(cmake|ninja|vcpkg|clang|clang\+\+|ffmpeg|ffprobe|svp-bench-tasks)$/ ||
    ($1 ~ /(^|\/)svp-builder$/ && $2 ~ /svp-builder/ && $3 ~ /^(build|build-batch)$/) {
        print "busy"
    }'
"""

REMOTE_RUN = r"""
set -eu
umask 077
base=${1:-${TMPDIR:-/tmp}}
scratch=$(mktemp -d "$base/svp-bench.XXXXXXXX")
trap 'rm -rf -- "$scratch"' EXIT
child=
launching=
interrupt() {
    trap '' HUP INT TERM
    [ -z "$launching" ] || child=${!:-}
    if [ -n "$child" ]; then
        # The native supervisor keeps the timing lock until its group is gone.
        kill "$child" 2>/dev/null || :
        wait "$child" 2>/dev/null || :
    fi
    exit 143
}
trap interrupt HUP INT TERM
cd "$scratch"
tar -xf -
mkdir session output
export DYLD_LIBRARY_PATH="$PWD/lib"
launching=yes
./svp-bench-tasks --reserve-worker < request.json > output/response.json &
child=$!
launching=
wait "$child"
child=
tar -cf - -C output .
"""


@dataclass(frozen=True)
class Mac:
    target: str | None
    cores: int
    memory: int
    models: frozenset = frozenset()
    layout: dict | None = None
    pairing: str | None = None
    address: str | None = None

    def supports(self, spec):
        memory = spec["resources"]["est_peak_rss_mb"] * BYTES_PER_MIB
        bundles = {row["bundle_blake3"].removeprefix("b3:") for row in spec["model_refs"]}
        return memory <= self.memory and (not self.target or bundles <= self.models)


def ssh(mac, script, *args):
    require(mac.target and not mac.target.startswith("-"), "pairing does not advertise an SSH target")
    address = str(ip_address(mac.address)).replace("%", "%%")
    # Discovery authenticates the worker route. Keep the saved SSH identity
    # for user/key selection and known_hosts, including when the address moved.
    alias = mac.target.rsplit("@", 1)[-1]
    return ["ssh", "-o", f"HostName={address}", "-o", f"HostKeyAlias={alias}",
            "-o", "StrictHostKeyChecking=yes", "-o", "UpdateHostKeys=no",
            "-o", "BatchMode=yes", "-o", f"ConnectTimeout={SSH_CONNECT_SECONDS}",
            "-o", f"ServerAliveInterval={SSH_KEEPALIVE_SECONDS}",
            "-o", f"ServerAliveCountMax={SSH_MISSED_KEEPALIVES}", "--", mac.target,
            shlex.join(["/bin/sh", "-c", script, "svp-bench", *map(str, args)])]


def discover(config, worker_builder=None):
    local_os = command(["sw_vers", "-buildVersion"]).decode().strip()
    cores = int(command(["sysctl", "-n", "hw.perflevel0.physicalcpu"]))
    # memory_pressure reports available physical memory as a percentage.
    # The OS can still reject a task if pressure changes during the check.
    total = int(command(["sysctl", "-n", "hw.memsize"]))
    free_line = next(line for line in command(["memory_pressure"]).decode().splitlines()
                     if line.startswith("System-wide memory free percentage:"))
    memory = total * int(free_line.split()[-1].rstrip("%")) // 100
    local = Mac(None, cores, memory)
    if worker_builder is False:
        return [local], []
    rows = json.loads(command([worker_builder or config.binary("svp-builder"), "workers", "list", "--json"]))

    def eligible(row):
        target = row["ssh_target"]
        address = (row.get("route") or {}).get("address")
        if not row["reachable"] or not target or not address:
            return None, {"pairing": row["pairing_id"], "reason": "no reachable SSH pairing"}
        facts = row["worker"]
        host = facts["host"]
        memory = max(0, facts["memory_available_bytes"] - facts["memory_reserve_bytes"])
        if (host["arch"] != "arm64" or host["os"]["build"] != local_os or
            facts["active_sessions"] > DISCOVERY_SESSIONS or facts["memory_pressure"] != "normal"):
            return None, {"pairing": row["pairing_id"], "reason": "incompatible or busy worker"}
        try:
            address = str(ip_address(address))
        except ValueError:
            return None, {"pairing": row["pairing_id"], "reason": "discovery returned an invalid SSH address"}
        layout = native(config.helper("tasks"), {"worker_root": row["root"]})
        mac = Mac(target, host["performance_cpus"], memory, frozenset(facts["model_bundles"]), layout,
                  row["pairing_id"], address)
        try:
            live = command(ssh(mac, PROBE)).decode().splitlines()
        except subprocess.CalledProcessError:
            live = []
        if live != [local_os]:
            return None, {"pairing": row["pairing_id"], "reason": "SSH unavailable or worker busy"}
        return mac, None
    with ThreadPoolExecutor() as pool:
        checked = list(pool.map(eligible, rows))
    # Several pairing records may refer to the same SSH endpoint.
    workers = {mac.target: mac for mac, _ in checked if mac is not None and mac.cores > 0}
    return [local, *workers.values()], [reason for _, reason in checked if reason]


def assign(jobs, machines):
    """Assign longest first; bill expected work against live CPU and RSS."""
    assignments = [[] for _ in machines]
    load = [0.0 for _ in machines]
    for job in sorted(jobs, key=lambda item: -item["spec"]["resources"]["est_seconds"]):
        spec = job["spec"]
        resources = spec["resources"]
        eligible = [i for i, mac in enumerate(machines) if mac.supports(spec) and
                    (not mac.target or mac.target in job["worker_tools"])]
        if job.get("expected") is not None:
            # The recorded compute time is in units of the Mac that ran it.
            # Match that pairing for timing; use a holdout to price work anew.
            eligible = [i for i in eligible if machines[i].pairing == job["captured_pairing"]]
            require(eligible, f"captured executor is unavailable for {spec['task_id']}; "
                              "enable its paired worker or use a holdout")
        require(eligible, f"no eligible Mac has the requested live resources: {spec['task_id']}")
        cost = {i: resources["est_seconds"] / max(1, min(machines[i].cores, resources["est_cpu_threads"]))
                for i in eligible}
        selected = min(eligible, key=lambda i: (load[i] + cost[i], len(assignments[i]), -i))
        load[selected] += cost[selected]
        assignments[selected].append(job)
    return assignments


def matching_tools(mac, tools, *, need_sherpa):
    # Reuse the pairing's bundled tools or a matching installation on the Mac.
    script = r"""
set -eu
name=$1
expected=$2
shift 2
[ "$name" != sherpa ] || set -- "$@" "${SHERPA_ONNX_LIB_PATH:-}"
for file do
    [ -f "$file" ] && [ -r "$file" ] || continue
    [ "$name" = sherpa ] || [ -x "$file" ] || continue
    digest=$(shasum -a 256 < "$file")
    if [ "${digest%% *}" = "$expected" ]; then
        printf '%s
' "$file"
        exit 0
    fi
done
exit 1
"""
    resolved = {}
    names = ["ffmpeg", "ffprobe"]
    if need_sherpa and "sherpa" in tools:
        names.append("sherpa")
    for name in names:
        captured = tools[name]
        try:
            path = command(ssh(mac, script, name, captured["sha256"], mac.layout[name], captured["path"]))
        except subprocess.CalledProcessError:
            if name == "sherpa":
                continue
            return {}
        resolved[name] = path.decode().strip()
    return resolved


def runtime_libraries(binary):
    """Use the candidate helper's private dylibs, resolved from its Mach-O."""
    load = command(["otool", "-l", binary]).decode().splitlines()
    rpaths = [line.strip().removeprefix("path ").split(" (offset ", 1)[0]
              for previous, line in zip(load, load[2:]) if previous.strip() == "cmd LC_RPATH"]
    files = {}
    pending = [binary]
    while pending:
        for line in command(["otool", "-L", pending.pop()]).decode().splitlines()[1:]:
            entry = line.strip().split(" (compatibility version ", 1)[0]
            if entry.startswith(("/System/Library/", "/usr/lib/")):
                continue
            require(entry.startswith("@rpath/"), f"unsupported worker library install name: {entry}")
            name = entry.removeprefix("@rpath/")
            if name in files:
                continue
            found = next((Path(root) / name for root in rpaths if (Path(root) / name).is_file()), None)
            require(found is not None, f"cannot resolve candidate worker library: {entry}")
            files[name] = found.resolve()
            pending.append(found)
    return files

def execute(mac, binary, remote_scratch, entries, output):
    """Transfer inputs and download outputs through one isolated worker session."""
    with tempfile.TemporaryFile(dir=output) as body, tempfile.TemporaryFile(dir=output) as result:
        with tarfile.open(fileobj=body, mode="w") as archive:
            archive.add(binary, "svp-bench-tasks")
            for name, path in runtime_libraries(binary).items():
                archive.add(path, f"lib/{name}")
            for name, path in entries.items():
                archive.add(path, name)
        body.seek(0)
        command(ssh(mac, REMOTE_RUN, remote_scratch or ""),
                stdin=body, stdout=result)
        result.seek(0)
        with tarfile.open(fileobj=result) as archive:
            # The payload archive must contain only regular files and directories.
            for item in archive.getmembers():
                require(item.isfile() or item.isdir(), f"unexpected remote archive member: {item.name}")
            archive.extractall(output, filter="data")
    return json.loads((output / "response.json").read_bytes())
