# Worker Fleet Setup on macOS

How to set up Macs as SVP workers for distributed builds, add new Macs to the
fleet, and keep every worker on the newest SVP build.

A worker is installed once. That install asks for the Mac's administrator
password one time. After that, pairing and every SVP update reach the worker
with no password, no SSH key, and no manual step.

## Requirements

- Apple Silicon Mac, on the same macOS version as the coordinators.
- An SVP install folder (`bin/`, `libexec/`, `share/`, about 130 MB) built with
  the runtime bundle (`cmake --install` with `SVP_RUNTIME_BUNDLE_DIR` set).
  Copy the whole folder, not only `bin/svp-builder`.
- Remote Login turned on, if you copy the install and run the install command
  over SSH. SVP itself does not use SSH for fleet workers.

Any number of Macs works, including one Mac with no workers.

## Terms

- **Coordinator:** a Mac that runs builds and sends work to workers.
- **Worker:** a Mac whose worker service runs that work. A Mac can be both.
- **Fleet:** the set of coordinators and workers that share one fleet secret.
- **Worker token** (`svpjoin1.…`): lets a new Mac join the fleet as a worker.
  It cannot pair other Macs or act as a coordinator. It admits new Macs for a
  limited time (7 days by default, at most 90).
- **Coordinator token** (`svpfleet1.…`): the whole fleet secret. Give it only
  to Macs that should send work. It does not expire.

## 1. Create the fleet (once)

On the first coordinator:

```bash
svp-builder workers fleet init
```

The fleet secret is stored in
`~/Library/Application Support/SVP/Fleet/fleet.json` (mode 0600).

## 2. Add more coordinators (optional)

On the first coordinator, print a coordinator token and pass it to each other
coordinator through stdin, so it never appears on a command line:

```bash
svp-builder workers fleet token --coordinator | ssh <user>@<coordinator> 'svp-builder workers fleet join -'
```

## 3. Install a new worker

1. On a coordinator, save a worker token to a file only you can read:

   ```bash
   umask 077; svp-builder workers fleet token > svp-worker-token.txt
   ```

   Use `--valid-days <n>` to admit new Macs for longer than 7 days.

2. Copy the SVP install folder and the token file to the new Mac.

3. On the new Mac, run the install from that folder and type the
   administrator password once when asked:

   ```bash
   <install>/bin/svp-builder worker install --join - < svp-worker-token.txt
   ```

   This installs the worker service (LaunchDaemon `org.svp.worker`) running
   the runtime of that install folder, stores the join credential (0600), and
   starts advertising the Mac as joinable. It also allows the Mac's private
   networks for local network access; the first time, restart the Mac once
   (see [Local network access](#local-network-access)). Delete the token file
   afterwards.

   `--dry-run` stages everything and prints the sudo command without running
   it.

## 4. Pairing (automatic)

Every coordinator of the fleet pairs joinable workers on its own, before each
`build --distributed`. To pair right away and push this Mac's runtime and
models:

```bash
svp-builder workers fleet pair
```

At its first pairing a worker receives a long-term fleet member key, so
coordinators that join the fleet later can still pair it after its worker
token has expired. Check the fleet with:

```bash
svp-builder workers list
```

## 5. Updates (automatic)

Install the new SVP build on the coordinator you build from. The next time it
talks to a worker (`build --distributed`, `build-batch`, `interlace
create-batch`, `workers sync`, or `workers fleet pair`), it pushes its runtime.
The worker checks every file against the runtime's BLAKE3 manifest,
test-starts it, waits until no job is running, switches to it, and restarts
itself. Coordinators wait for a restarting worker instead of dropping it.

To update every worker at once, run `svp-builder workers sync <worker>` for
each paired worker, or `svp-builder workers fleet pair`.

Rules:

- A worker never moves to an older build. The newest build wins, by the
  release stamp the install writes (`libexec/svp/runtime/release.json`).
- If the new runtime fails its test-start, the worker stays on its current
  runtime and logs why.
- Jobs always run on the runtime of the coordinator that sent them.
- Old runtimes are not deleted.

## How the worker service is laid out

- Worker root: `/Library/Application Support/SVP/Worker`, owned by the worker
  user.
- `<worker root>/current` links to `runtimes/<runtime-id>`. The LaunchDaemon
  runs `<worker root>/current/bin/svp-builder worker serve --root <worker
  root>`. The worker repoints this link itself when it updates, which is why
  updates need no password.
- Log: `<worker root>/logs/agent.log`.
- Pairings: `<worker root>/pairings/`. Pairings added while the worker runs
  are served immediately, on the same port.

## Macs paired over SSH

`svp-builder workers pair <user>@<host> [--system-service]` still works and
installs the same self-updating layout. A worker whose LaunchDaemon still
names a fixed `runtimes/<id>/bin/svp-builder` path does not update itself; it
must be moved once to the `current` layout (repoint the plist to
`<worker root>/current/bin/svp-builder`, which needs sudo on that Mac).

## Network and firewalls

- Coordinators find workers with Bonjour: mDNS on UDP 5353 (multicast
  224.0.0.251 and ff02::fb). Macs on different subnets or VLANs need mDNS
  allowed or reflected between them. A network that carries no multicast
  between the Macs needs a [peers file](#networks-without-multicast).
- Each worker service listens on two TCP ports:
  - **7461:** builds. Every coordinator's sessions and route measurements,
    and the source relay between workers.
  - **7462:** fleet joins. Only on Macs installed with `worker install
    --join`.
- Coordinators only connect out. A worker building a video another Mac
  handed it (`--coordinators`) connects out to the other workers the same
  way. During a distributed build, workers also connect to each other on
  7461 to pass the source along ([one link, many
  workers](#one-link-many-workers)), so workers must be able to reach each
  other there as coordinators reach them. A Mac that is also a worker
  listens on the same two ports.
- Everything on both ports is TLS 1.2 with a pre-shared key: each pairing's
  key for builds, a one-time key for each hop of a source relay, the fleet's
  worker key for joins. A connection without a key the worker holds is
  dropped during the handshake.

To use other ports on a Mac, add `--port <n>` and `--join-port <n>` after
`worker serve --root <worker root>` in the job's plist, then reload the job.
Fleet workers and `--system-service` workers run a LaunchDaemon:

```bash
sudo launchctl bootout system/org.svp.worker
sudo launchctl bootstrap system /Library/LaunchDaemons/org.svp.worker.plist
```

Workers paired over SSH without `--system-service` run a LaunchAgent; as the
worker user:

```bash
launchctl bootout gui/$(id -u)/org.svp.worker
launchctl bootstrap gui/$(id -u) ~/Library/LaunchAgents/org.svp.worker.plist
```

Updates keep the plist, so the ports stay. Installing the worker again writes
a new plist without them. `0` lets macOS choose a free port each time the
service starts. If a port is taken, the service logs why in `agent.log` and
launchd starts it again.

## One link, many workers

The coordinator runs its own tasks while workers prepare and receive the
source. An uncapped fleet can run calibrated audio or text-embedding tasks
using their own inputs while the video is still travelling. Video tasks and
all tasks in a capped fleet wait for verified video and completed
preparation. With `--require-workers`, the coordinator first waits for the
requested number of workers eligible for tasks. Before writing a package or
SVPI it waits for supply to settle and checks the minimum again. Cancelling
the build also closes active supply connections. A failure of the build's own
work closes them too, once the stages still running on this Mac have ended,
and is then the error the build reports.

Workers pass the source along a chain. Each can forward a chunk while
receiving the next, so the coordinator normally sends one copy. Workers
check each chunk and verify the whole source before using it in a task.

A worker is sent its own copy by the coordinator instead when it runs an SVP
release from before the relay, when the worker before it cannot reach it
(see [Local network access](#local-network-access) and [Network and
firewalls](#network-and-firewalls)), or when the relay into it breaks part
way. The build log says which. Its output is the same either way; only the
wait differs.

`--max-workers <n>` (or `SVP_MAX_WORKERS=<n>` in the coordinator's
environment) makes a build use at most `n` paired workers. The workers it
starts first share the relay; one that replaces a worker that is not ready
is sent its own copy. They are prepared
in pairing id order, at most `n` at a time, and one that is not ready (an
offline Mac, say) is replaced by the next pairing until `n` are ready, so
the choice is stable while the pairings and their health stay the same. A
fleet coordinator pairs newly joined Macs before the cap is applied, so a new
pairing can change which `n` are chosen. Macs the cap leaves out may still be
contacted by fleet discovery, but get no build session and no source copy;
the build log says how many were left out. A worker that fails part way
through its copy has cost that partial copy. Offline Macs are tried one after
another within a slot, so several early in pairing order can delay the next
worker's preparation. Without a cap (0) they are all tried at once.

The default, 0, uses every paired worker. It only caps a build that is
already distributed (`--distributed` or `--require-workers`): set in a
service's environment, it leaves that service's local builds local, and a
malformed value is an error only for a distributed build. A
`--require-workers` above it is refused. It applies to this Mac's builds
only: a video handed to another Mac (`--coordinators`) uses all of that
Mac's workers, since the cap is not sent with the video.

```bash
svp-builder build "$SVP_VIDEO_PATH" --out out.svp --distributed --max-workers 5
```

## Networks without multicast

Give the coordinator a peers file and it reads its workers' addresses from the
file, making no Bonjour call. Workers need nothing. Put `--peers-file <path>`
(or the environment variable `SVP_PEERS_FILE`) before the command:

```bash
svp-builder --peers-file ~/svp-peers workers list
```

One worker per line; `#` starts a comment:

```
# <ip address> [port=<n>] pairing=<id> | worker=<id> [<key>=<value> ...]
# <ip address> [port=<n>]
192.168.50.12 port=7461 pairing=cp_ab12
192.168.50.13 worker=wk_9f
fe80::1%en0 port=7462 pairing=jn_77 fleet=fl_3 join=token
192.168.50.14
```

- The address is an IPv4 or IPv6 literal (host names are not looked up); the
  port is 7461 unless given.
- The `key=value` entries are those of the worker's Bonjour record
  (`pairing`, `worker`, `fleet`, `join`), and a line is matched as the record
  would be. A record line must name its worker with `pairing=` (a pairing id,
  as `workers list` shows) or `worker=` (a worker id, once the coordinator
  knows it). Fleet joins use the lines with `fleet=` and `join=` the worker
  advertises on its join port (7462).
- On each worker, run `svp-builder worker records --root <worker root>
  --address <ip>` as the worker's user (with the `--port` and `--join-port`
  the service runs with) and copy its lines into the file. It prints the
  records the worker advertises: its `worker=` line and, for a joinable worker,
  its join line. The `join=` value changes from `token.…` to `member` once the
  worker is paired, so print the lines again after pairing. A coordinator that
  paired by `workers pair` and has no worker id yet needs a `pairing=` line
  instead, with the id from `workers list`.
- A line with an address and nothing else (an address line) means "a paired
  worker may be here", for Macs that are listed by address alone, such as ones
  that follow DHCP. Fleet joins ignore address lines.
- To reach a worker, the coordinator tries at once the record lines that name
  it and the address where it last answered. Only when none of them
  authenticates (or the first attempt times out) does it try the other address
  lines, the ones no other worker answered at first. It remembers the address
  that answered in a file of its own beside the pairings
  (`PeerAddresses/<pairing id>.json`), so a connection is normally one
  handshake. With nothing remembered yet, as after pairing, every address line
  is tried once.
- A peer at an address line that fails the handshake is not the worker, so the
  connection fails with `no_route` and can be retried, for instance while the
  worker restarts. A record line that fails the handshake still fails with
  `authentication_failed`.
- The address is only where to try. The pairing key still decides whether the
  Mac there is the worker; one that does not hold it fails the TLS handshake.
- The file is read when the command starts, so a mistake stops it before any
  work, and again at every connection, so a change applies without a restart.
  A line that does not parse, or a file that is missing or unreadable, fails
  with its line number; it never falls back to Bonjour. Replace the file
  atomically (write a new one, then rename it over the old).
- The file must be a regular file of at most 1 MiB that only its owner and
  group may write. A file any user may write is refused, since it would decide
  where this Mac sends its builds. Its owner is not checked, so a file an
  orchestrator owns can be read by the account that builds. Keep it in a
  folder only trusted accounts can write, since whoever can write the folder
  can replace the file.
- With `SVP_PEERS_FILE` set in a shell, every `svp-builder` command needs the
  file, including `worker serve`.
- A route from a peers file has no interface, so it ranks with wired routes
  (loopback addresses rank first); Wi-Fi is not demoted.
- A worker passing the source on in a relay never reads the file: it
  measures the addresses the next worker reports for itself and connects on
  the best route.

## Local network access

macOS local network privacy denies a worker service's outbound connections
when the service runs as a person's account, which Apple's exemption for
launchd daemons does not cover; a daemon running as root or as a role
account (such as `_www`) is not affected. A worker connects out in two
cases: when it builds a video another Mac handed it, to spread that video
over the other workers, and during a distributed build, to pass the source
on to the next worker of the relay. Without access it builds a handed-off
video alone, and its log says the other workers are not used because "macOS
denies this process local network access"; in a relay, the next worker is
sent its copy by the coordinator instead, and the coordinator's log says
why.

The worker install therefore adds every private, link-local, and unique-local
range to Apple's site setting for this (`com.apple.network.local-network`,
keys `AllowedEthernetLocalNetworkAddresses` and
`AllowedWiFiLocalNetworkAddresses`), keeping any range already there. macOS
then treats those networks as not local for every program on that Mac. It
needs macOS 15.5 or later (on older macOS the install says so and skips it)
and takes effect after a restart.

A worker installed before this needs it once. On that Mac, run:

```bash
for key in AllowedEthernetLocalNetworkAddresses AllowedWiFiLocalNetworkAddresses; do
  for network in 10.0.0.0/8 172.16.0.0/12 192.168.0.0/16 169.254.0.0/16 fc00::/7 fe80::/10; do
    sudo defaults read com.apple.network.local-network "$key" 2>/dev/null |
      grep -qF "\"$network\"" ||
      sudo defaults write com.apple.network.local-network "$key" -array-add "$network"
  done
done
```

Then restart it.

A coordinator started from Terminal or over SSH has access. One started by a
LaunchAgent or an app needs that program granted Local Network access (System
Settings > Privacy & Security > Local Network); a LaunchAgent that runs
`svp-builder` itself is denied.

## Troubleshooting

- **A worker is not found:** check that its service runs (`pgrep -fl "worker
  serve"`) and read `<worker root>/logs/agent.log`. A failed Bonjour
  advertisement is retried in the background and never stops the service.
- **A new Mac never pairs:** its worker token may have expired. Print a new
  token and run `worker install --join` again on that Mac.
- **A worker did not update:** the log names the reason, for example a failed
  test-start. Workers only switch when no job is running.
- **A handed-off video used no other workers:** if its log says "macOS denies
  this process local network access", see
  [Local network access](#local-network-access).
- **Remove a fleet worker from a coordinator:** fleet workers have no SSH
  target, so use `svp-builder workers unpair --forget <pairing-id>`.
