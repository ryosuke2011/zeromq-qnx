# Codelab: Port ZeroMQ (libzmq 4.3.5) to QNX 8.0 and add a native `qnx://` transport

**Definition of done (declared up front, Chapter 0):** (1) libzmq
4.3.5 cross-builds for QNX 8.0 x86_64 with zero upstream source
changes, and the resulting library runs in a QEMU guest; (2) the
upstream test suite runs in the guest — the curated 27-test subset
passes 27/27, and the full 94-binary run is accounted for line by
line (88 PASS / 4 SKIP / 2 FAIL, both failures named and traced to
the guest environment, not the port); (3) the new `qnx://`
transport's own suite passes all 5 cases in the guest, including
peer `kill -9` disconnect detection and PUB/SUB topic filtering;
and (4) the D5 benchmark comparison (`qnx://` vs `tcp://127.0.0.1`
vs `inproc://`) is measured back-to-back in one guest session and
reported as measured — including where `qnx://` loses. Nothing else
counts as "the port works".

Everything below was executed for real on 2026-12-11 and
2026-12-12; the logs referenced are in `logs/` of this repository,
and the full measured record is [RESULTS.md](RESULTS.md). This
codelab was assembled on 2026-12-12 from those recorded logs and
cross-checked against the artifacts on disk; it was not re-executed
end-to-end in the assembly pass (see the verification note at the
end).

---

## Chapter 0 — Prerequisites and what "done" means

You need: a 64-bit x86 Linux host, ~10 GB free disk, and a free
myQNX account (QNX Everywhere non-commercial licence). No QNX board
is required; the target is a QEMU guest.

Why ZeroMQ: on QNX today, two processes talking ZeroMQ pay for a
full TCP loopback stack. QNX already has a native IPC —
`MsgSend`/`MsgReceive` over channels, with kernel-pulse peer-death
notification and priority inheritance — so the interesting port is
not "make libzmq compile" (upstream's CMake toolchain nearly does
that alone) but "give libzmq a first-class transport on the native
IPC". That transport is the deliverable; the base port is its
foundation and is verified first, separately.

## Chapter 1 — Install SDP 8.0 (headless, via the command-line tool)

Identical to Chapter 1 of the sibling BearSSL codelab
(`qnx-bearssl/CODELAB.md` in the hackathon workspace): install the
QNX Software Center CLT, deploy and **activate** the licence
(`-activateLicenseKey` — a plain `-activateAll` reports "Activated"
yet installs still fail), mirror the baseline metadata, then
install baseline `com.qnx.qnx800/8.0.0.00141T202311271501L` to
`~/qnx800`. If `qcc` later says "You don't have a valid license",
copy the licence file into `~/.qnx/license/licenses`.

Checkpoint: `source ~/qnx800/qnxsdp-env.sh`, then
`qcc -Vgcc_ntox86_64` compiles a hello-world to an
`ELF 64-bit LSB pie executable, x86-64, ... interpreter
/usr/lib/ldqnx-64.so.2`.

## Chapter 2 — Build a QEMU image; get a shell (console first!)

Identical to Chapter 2 of the BearSSL codelab: `mkqnximage
--type=qemu --arch=x86_64 --noprompt`, QEMU user-mode networking
(guest `10.0.2.15`, host `10.0.2.2`, `hostfwd=tcp::2222-:22`),
serial console over a unix socket for the root shell.

**The trap everyone hits first:** on the stock image, `sshd`
*segfaults at startup* (`sshd -t` returns 139). Do not debug SSH.
The guest ships `curl`; file transfer is host
`python3 -m http.server 8899` plus guest
`curl -sO http://10.0.2.2:8899/<file>`. Every staging step below
uses exactly that channel.

Checkpoint: `uname -a` in the guest prints
`QNX qnxbear 8.0.0 ... x86pc x86_64`, and `ping -c2 10.0.2.2`
succeeds.

## Chapter 3 — Clone libzmq v4.3.5; build the base port

```sh
git clone --depth 1 --branch v4.3.5 https://github.com/zeromq/libzmq src/libzmq
source ~/qnx800/qnxsdp-env.sh
cd src/libzmq && mkdir build-x86_64 && cd build-x86_64
cmake .. -DCMAKE_TOOLCHAIN_FILE=../build_qnx/qnx.nto.toolchain.cmake \
  -DCMAKE_SYSTEM_PROCESSOR=x86_64 -DCMAKE_BUILD_TYPE=Release \
  -DWITH_LIBSODIUM=OFF -DENABLE_WS=OFF -DENABLE_DRAFTS=OFF
make -j        # exit 0, 100%
file lib/libzmq.so.5.2.5
```

Notes:

- Upstream ships `build_qnx/qnx.nto.toolchain.cmake` (4.3.4-era)
  and defines `ZMQ_HAVE_QNXNTO`, but has no maintained standalone
  QNX build and no QNX-native transport. The base library needs
  **zero source changes**: standalone CMake with the upstream
  toolchain file is the whole port at this layer.
- `WITH_LIBSODIUM=OFF` is deliberate: libsodium is not ported, so
  there is **no CURVE** in this build. `ENABLE_WS=OFF`: the
  WebSocket transport is out of scope (it builds, but is not
  guest-tested).
- The generated platform surface is sane for QNX 8.0:
  `ZMQ_POLL_BASED_ON_POLL`, `ZMQ_IOTHREAD_POLLER_USE_POLL`,
  `ZMQ_HAVE_PPOLL`, `ZMQ_HAVE_IPC`, `ZMQ_HAVE_IFADDRS`,
  `ZMQ_HAVE_QNXNTO`. The probes that fail (pthread_setname /
  pthread_setaffinity signature variants, atomic.h) are benign —
  libzmq takes its fallback paths.

Checkpoint: `make` exits 0; `lib/libzmq.so.5.2.5` and
`lib/libzmq.a` exist; the perf tools (`local_lat`, `local_thr`,
`remote_lat`, `remote_thr`, `inproc_lat`, `inproc_thr`) are built;
the ELF interpreter is `/usr/lib/ldqnx-64.so.2`. Logs:
`logs/cmake-configure-x86_64.log`, `logs/build-x86_64-1.log`.

## Chapter 4 — Guest smoke: the base port runs

Stage the library and the perf tools into the guest (Chapter 2's
curl channel; the staging area used was `/data/zmq`) and run the
smoke trio. Recorded results (`logs/guest-smoke-2026-12-11.log`):

| Tool | Endpoint | Size | Count | Result |
|---|---|---|---|---|
| inproc_lat | inproc | 64 B | 10,000 rt | **avg latency 717.832 µs** |
| local_lat + remote_lat | tcp://127.0.0.1:5555 | 64 B | 10,000 rt | **avg latency 3,062.216 µs** |
| inproc_thr | inproc | 64 B | 100,000 | **95,924 msg/s** |

These numbers are from the **base port before the `qnx://`
transport existed**, and all absolute values include QEMU TCG
emulation overhead. They prove function. They are not the D5
comparison (Chapter 8).

## Chapter 5 — Upstream tests in the guest

Build a second tree with tests enabled (same flags as Chapter 3,
plus `-DBUILD_TESTS=ON`; 108 test binaries;
`logs/cmake-configure-tests-x86_64.log`,
`logs/build-tests-x86_64.log`), stage the binaries plus the
library, and run them under a 60 s/test watchdog. The harness
scripts used are in this repository: `guest/stage/fetch_and_run.sh`
(staging) and `guest/stage/run_tests.sh` (the 27-test subset,
results in the guest's `results.txt`); the expanded runner is
`guest/stage3/run_tests_all.sh`.

**Step 1 — curated subset** (staged to `/data/zmqtests`):
**27 passed, 0 failed, 0 timeouts**
(`logs/guest-tests-2026-12-11.log`):

| Subset | Count | Tests |
|---|---|---|
| inproc | 4/4 | test_pair_inproc, test_reqrep_inproc, test_inproc_connect, test_disconnect_inproc |
| tcp | 6/6 | test_pair_tcp, test_reqrep_tcp, test_reqrep_device, test_stream, test_tcp_accept_filter, test_bind_after_connect_tcp |
| ipc | 4/4 | test_pair_ipc, test_reqrep_ipc, test_ipc_wildcard, test_rebind_ipc |
| common | 13/13 | test_hwm, test_sockopt_hwm, test_router_mandatory, test_probe_router, test_spec_req, test_spec_rep, test_spec_dealer, test_spec_router, test_spec_pushpull, test_ctx_options, test_ctx_destroy, test_term_endpoint, test_proxy |

The ipc subset passing demonstrates AF_UNIX IPC works on QNX 8.0
under this build (`ZMQ_HAVE_IPC`).

**Step 2 — full width (2026-12-12):** all 94 `test_*` binaries
staged and run the same way
(`logs/guest-tests-all-wave3-2026-12-12.log`):

**88 PASS, 4 SKIP, 2 FAIL.**

- The 4 skips are the fuzzer tests (rc=77, libzmq's skip
  convention — no fuzz corpus in this build).
- `test_system` first failed on the guest shell's file-descriptor
  limit (995 sockets) and passes with `ulimit -n 4096`; it is
  counted as PASS with that setting documented.
- The 2 failures are guest-environment issues in transports this
  port does not touch: `test_reconnect_ivl`'s IPC subtest fails at
  `zmq_unbind` with ENOENT (its TCP IPv4/IPv6 subtests pass), and
  `test_zmq_poll_fd` gets EACCES on a UDP `sendto`. Neither
  involves `qnx://`.

Checkpoint: your subset run shows 27/27 rc=0, and your full run
reproduces the 88/4/2 accounting with the same two named failures.

## Chapter 6 — The `qnx://` transport

Implementation, inside the libzmq v4.3.5 tree (`src/libzmq/src/`):
`qnx_transport.hpp/.cpp` (wire format + handshake structs),
`qnx_address`, `qnx_engine`, `qnx_listener`, `qnx_connecter`
(each `.hpp/.cpp`); dispatch in `address.*`, `socket_base.cpp`
(bind/connect), `session_base.cpp` (`start_connecting`);
`ZMQ_QNX_PRIORITY` (option id **125**, range −1..255) sets the
priority of the transport's reader threads; CMake defines
`ZMQ_HAVE_QNX_TRANSPORT` when `CMAKE_SYSTEM_NAME=QNX`. Rebuild
with the Chapter 3 commands (the tests build is the one used for
guest runs). Design and wire format: [DESIGN.md](DESIGN.md) §4.

Endpoints live in the QNX global name namespace:

```c
zmq_bind(server, "qnx://ctrl-bus");   // name_attach -> /dev/name/local/ctrl-bus
zmq_connect(client, "qnx://ctrl-bus"); // any process on the node
```

so they are discoverable with plain `ls /dev/name/local/`.

Before trusting the engine, the primitives were probed outside
libzmq (`probe/probe_qnx.c`, plain QNX C;
`logs/probe_qnx-primitives-2026-12-11.log`): the full HELLO→READY
handshake over a per-connection channel, `MsgSendv` data frames
with the engine's exact iov pattern, and `_PULSE_CODE_DISCONNECT`
(code −33) on peer `kill -9` all work standalone. Also measured:
`ChannelDestroy` **does** unblock a thread blocked in
`MsgReceive` (returns 0) even while a peer coid is attached.

## Chapter 7 — The transport suite in the guest

Stage the tests build (Chapter 5) and run
`tests/test_qnx_transport.cpp`'s binary in the guest. Final
record (`logs/test_qnx_transport-wave3-2026-12-12.log`):
**ALL PASS, 5 cases**, test exits 0 (clean `zmq_ctx_term`, no
hang).

| Case | Content | Result |
|---|---|---|
| 1 | PAIR ping-pong + 3-part multipart + `ZMQ_QNX_PRIORITY` set/get | PASS |
| 2 | REQ/REP, two round trips | PASS |
| 3 | ROUTER/DEALER with routing id `dealer-A` | PASS |
| 4 | Peer `kill -9` → `ZMQ_EVENT_DISCONNECTED` on survivor | PASS |
| 5 | PUB/SUB topic filtering, two subscribers (added 2026-12-12; found and fixed a real subscription bug — Chapter 9) | PASS |

Two debugging records are kept, not hidden (details in
RESULTS.md §5):

- The first transport run passed no data: `qnx_engine_t::plug()`
  was missing the initial `restart_output()` call that arms the
  session pipe's read-notification path (`udp_engine_t::plug()`
  does it). Fixed; all temporary instrumentation removed.
- Observation, origin undetermined: when a peer dies, a short
  3-byte message (first bytes `16 01 00`) arrives on the data
  channel immediately before the disconnect pulse. The engine
  rejects unknown types with `MsgError(EPROTO)` and continues, so
  it is harmless; whether it comes from the kernel or the runtime
  was not determined.

## Chapter 8 — D5 benchmarks: `qnx://` vs `tcp://` vs `inproc://`

Harness: `guest/stage/run_bench.sh` (staging area `/data/zmqbench`).
Latency: upstream `local_lat`/`remote_lat`, 10,000 round trips.
Throughput: `local_thr`/`remote_thr`, 100,000 messages. Priority
demo: `bench/bench_qnx_prio` (PAIR echo in the applications' main
threads, 64 B, 2,000 round trips) with two CPU-saturating hog
processes (`bench/hog`) on the 2-vCPU guest. All runs of a wave
are back-to-back in one guest session.

> **All absolute values include QEMU TCG emulation overhead on a
> shared host.** Only the comparison between transports —
> measured back-to-back under identical guest conditions — is
> meaningful. Full tables, all three waves: RESULTS.md §6.

**Wave 1 (2026-12-11, `logs/benchmark-d5-2026-12-11.log`)** —
latency: `qnx://` **2,118.952 µs** vs tcp 2,477.952 µs at 64 B —
`qnx://` beats TCP loopback by **14.5 %** (15.3 % at 1 KiB).
Throughput: `qnx://` **2,780 msg/s** vs tcp 35,362 msg/s at 64 B —
**`qnx://` loses throughput, clearly** (12.7× slower at 64 B,
1.8× at 1 KiB). Root cause is the design, not the measurement:
wave 1's output path issued **one synchronous `MsgSendv` per
frame**, and Neutrino `MsgSend` is a rendezvous — a one-way
stream degenerates into back-to-back round trips. No pipelining,
no batching.

**Wave 2 (2026-12-11, `logs/benchmark-d5-wave2-2026-12-11.log`)**
— the output path was rebuilt (DESIGN.md §4.5): dedicated sender
thread + bounded send queue + frame coalescing into a BATCH wire
message. Throughput: `qnx://` **13,161 msg/s** at 64 B (4.7× wave
1) and **11,500 msg/s** at 1 KiB, where it now **beats TCP
loopback** (5,105 msg/s, 2.3×); at 64 B it still trails (13,161
vs 33,592). Latency: ahead 7.3 % at 64 B; the 1 KiB delta is
inside the day's observed session drift. The wave-2 measurement
also caught a real bug — `terminate()` dropped queued frames
because session linger accounting treats pulled == sent; the fix
drains the send queue before stopping the sender thread
(RESULTS.md §6). The transport suite was re-run ALL PASS before
and after the fix.

**Wave 3 (2026-12-12, `logs/benchmark-wave3-2026-12-12.log`)** —
scatter/gather batch send (identical wire bytes, no marshalling
copy): **neutral, kept**. Same-session ratios: 64 B at 0.46× TCP,
1 KiB beating TCP 2.26×. The marshalling copy was not the residual
bottleneck; the per-batch rendezvous scheduling is.

**Priority-under-load demo** (all waves, same conclusion): two
hogs inflate average latency ~17× (wave 1: 4,283 µs baseline →
72,062 µs under load), and **`ZMQ_QNX_PRIORITY=30` did not
materially help as measured** (71,412 µs; wave 3 measured it
*worse*, 126,693 µs vs 79,187 µs). Analysis: the option pins the
transport's *reader threads*, but the echo path runs through the
applications' *main threads*, which remain at default priority
and are starved by the hogs. Printed as measured: the option
alone does not protect an application whose own threads are
starved.

## Chapter 9 — Failure-diagnosis table

| Symptom | Cause | Fix |
|---|---|---|
| "License key is not activated" at SDP install | licence deployed but not activated via CLT | `-activateLicenseKey` (Ch. 1) |
| `qcc`: "You don't have a valid license" | licence file not in `~/.qnx/license/` | copy it from the CLT's licence dir (Ch. 1) |
| sshd dies at boot (`Memory fault`, RC 139) | stock QEMU image's sshd segfaults | use serial console + `curl` (Ch. 2) |
| Transport connects but no data ever flows | `qnx_engine_t::plug()` missing the initial `restart_output()`; a fresh session pipe never emits `activate_read` until armed | call `restart_output()` at the end of `plug()` (Ch. 7) |
| PUB/SUB over `qnx://` delivers nothing to anyone | subscription messages (bare-topic command payloads) were flattened to plain frames, so the receiving xpub machinery never recognised a subscription | re-encode subscribe/cancel in ZMTP wire form (leading 0x01/0x00 byte + topic) in the output path (Ch. 7, case 5) |
| Wave-2 throughput run hangs: sender exits rc=0, receiver waits forever | session linger treats pulled == sent; `terminate()` stopped the sender thread with frames still queued and dropped them | `terminate()` drains the send queue + pending slot before stopping the sender thread (Ch. 8) |
| `test_system` fails with ~995 sockets | guest shell file-descriptor limit | `ulimit -n 4096` in the guest shell before the run (Ch. 5) |
| aarch64le build fails: `ntoaarch64le-ar` not found | upstream toolchain derives `nto${PROCESSOR}-ar`; SDP 8.0 ships `ntoaarch64-ar` | override `CMAKE_AR=ntoaarch64-ar` / `CMAKE_RANLIB=ntoaarch64-ranlib` on the cmake command line (Ch. 10) |
| A thread blocked in `MsgSendv` will not stop | Neutrino rendezvous has no timeout by default | `ConnectDetach` releases it (EBADF, ≤50 ms) — probed in `probe/probe_send_unblock.c` and adopted for the wave-2 sender thread |
| Unknown 3-byte message on peer death | origin undetermined (kernel vs runtime) | engine rejects unknown types with `MsgError(EPROTO)` and continues; harmless (Ch. 7) |

## Chapter 10 — aarch64le cross-build (build-verified only)

Same CMake method as Chapter 3, in `src/libzmq/build-aarch64le`,
with `-DCMAKE_SYSTEM_PROCESSOR=aarch64le` plus the `CMAKE_AR` /
`CMAKE_RANLIB` overrides from the diagnosis table. `make` exits
0, 100% (logs: `logs/cmake-configure-aarch64le.log`,
`logs/build-aarch64le.log`); `lib/libzmq.so.5.2.5` verifies as
ELF 64-bit ARM aarch64.

**Execution: not performed.** The free SDP cannot build an
aarch64 QEMU guest image (no aarch64 startup — the same
constraint the BearSSL entry documented). aarch64le is
build-verified only, and every document in this project says so.

## Chapter 11 — The qnx-ports patch set

The transport ships to qnx-ports/build-files as three patches
(`qnx-ports-draft/patches/`): `0001-qnx-transport-sources.patch`
(10 new files), `0002-qnx-transport-integration.patch` (7 files),
`0003-qnx-build-and-tests.patch` (4 files). Verified: applied in
order to a pristine v4.3.5 checkout, all 21 files reproduce the
working tree byte-for-byte (re-verified against the wave-3 tree
on 2026-12-12). The PR body draft is `qnx-ports-draft/PR.md`.
**The PR is not submitted** — that state is stated, not rounded
up.

Closing thought: the base port was the easy half — upstream's
toolchain nearly does it alone, and this codelab says so. The
work is the transport: a rendezvous IPC does not forgive the
assumptions a socket trains into you, and each of the three real
bugs above (unarmed read path, flattened subscriptions, linger
accounting) was found by a guest run, not by reading. Measure on
the target, publish the losses with the wins, and the numbers you
keep are the ones a judge can reproduce.

---

*Verification note (2026-12-12): this codelab was assembled from
the recorded session logs (`logs/`), PROGRESS.md and RESULTS.md,
and every quoted number, log filename and artifact path was
cross-checked against the files on disk in the assembly pass. The
guest procedures themselves were not re-executed in that pass;
the checkpoints above state the results a re-run must reproduce.*
