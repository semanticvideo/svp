"""Configuration, subprocess lifetime, and evidence file helpers."""
from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path
import re
import signal
import subprocess

# Grace period for an interrupted process group to release its files before
# SIGKILL. Normal builds and task executions have no deadline.
TERMINATION_GRACE_SECONDS = 2
ACTIVE_PROCESS_GROUPS = set()
INTERRUPTED = False


def read(path):
    return json.loads(path.read_bytes())


def write(path, value):
    with path.open("x") as stream:
        json.dump(value, stream, indent=2, sort_keys=True, allow_nan=False)
        stream.write("\n")
    return digest(path)


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def files_digest(paths, root):
    return {str(path.relative_to(root)): digest(path) for path in sorted(paths)}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def signal_group(group, sig):
    try:
        os.killpg(group, sig)
    except ProcessLookupError:
        pass


def interrupt_groups():
    # Python receives terminal signals on the main thread. Leaf subprocesses
    # run in separate sessions from executor threads and need a direct signal.
    global INTERRUPTED
    INTERRUPTED = True
    for group in tuple(ACTIVE_PROCESS_GROUPS):
        signal_group(group, signal.SIGKILL)


def command(args, *, cwd=None, env=None, input=None, stdout=subprocess.PIPE,
            stderr=subprocess.PIPE, stdin=None):
    if INTERRUPTED:
        raise KeyboardInterrupt
    args = list(map(str, args))
    with subprocess.Popen(args, cwd=cwd, env=env, start_new_session=True,
                          stdin=subprocess.PIPE if input is not None else stdin,
                          stdout=stdout, stderr=stderr) as process:
        ACTIVE_PROCESS_GROUPS.add(process.pid)
        try:
            try:
                if INTERRUPTED:
                    # An interruption can land between the launch and
                    # registration. This group missed the handler snapshot.
                    signal_group(process.pid, signal.SIGKILL)
                    raise KeyboardInterrupt
                output, errors = process.communicate(input)
            except BaseException:
                signal_group(process.pid, signal.SIGTERM)
                try:
                    process.wait(timeout=TERMINATION_GRACE_SECONDS)
                except subprocess.TimeoutExpired:
                    pass
                signal_group(process.pid, signal.SIGKILL)
                process.wait(timeout=TERMINATION_GRACE_SECONDS)
                raise
        finally:
            ACTIVE_PROCESS_GROUPS.discard(process.pid)
        if process.returncode:
            notes = errors.decode(errors="replace").strip() if errors else ""
            raise subprocess.CalledProcessError(process.returncode, args, output, notes)
    return output


def native(binary, request, *args):
    return json.loads(command([binary, *args], input=json.dumps(request).encode()))


@dataclass(frozen=True)
class Config:
    checkout: Path
    build: Path
    output: Path
    scratch: Path
    manifest: Path
    videos: dict
    jobs: int | None
    capture_bytes: int | None

    @classmethod
    def load(cls, args):
        checkout = args.checkout.resolve(strict=True)
        build = args.build.resolve(strict=True)
        cache = (build / "CMakeCache.txt").read_text()
        require(f"CMAKE_HOME_DIRECTORY:INTERNAL={checkout}" in cache.splitlines(),
                "the configured build does not belong to --checkout")
        manifest = args.manifest.resolve(strict=True)
        entries = read(manifest)
        require(isinstance(entries, dict) and entries, "manifest must map case names to video paths")
        videos = {}
        for name, path in entries.items():
            require(re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_-]*", name), f"invalid case name: {name}")
            video = (manifest.parent / Path(path).expanduser()).resolve(strict=True)
            require(video.is_file(), f"video is not a file: {video}")
            videos[name] = video
        output, scratch = args.output.resolve(), args.scratch.resolve()
        for folder in (output, scratch):
            folder.mkdir(parents=True, exist_ok=True, mode=0o700)
        return cls(checkout, build, output, scratch, manifest, videos, args.jobs, args.capture_bytes)

    def binary(self, name):
        return self.build / "tools" / name / name

    def helper(self, name):
        return self.build / "tools/svp-bench" / f"svp-bench-{name}"

    def toolchain_receipt(self):
        binaries = [self.binary("svp-builder"), self.binary("svp-validator")]
        binaries.extend(self.helper(name) for name in ("tasks", "replay", "capture"))
        return files_digest(binaries, self.build)

    def video_receipt(self):
        return {name: {"path": str(path), "sha256": digest(path)} for name, path in self.videos.items()}
