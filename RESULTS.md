# RESULTS — ZeroMQ on QNX 8.0 (measured values only)

Every number below comes from a log file in `logs/` produced by an
actual run. Anything not measured is listed in §7 as not measured —
nothing is estimated or extrapolated.

## 0. Environment

- Host SDP: QNX SDP 8.0 (`~/qnx800`)
- Guest: QEMU x86_64, QNX 8.0.0 (`QNX qnxbear 8.0.0 x86pc x86_64`),
  user-net, serial console; file transfer via host `http.server`
  + guest `curl` (stock guest sshd segfaults)
- Upstream: libzmq v4.3.5 (`src/libzmq`, tag v4.3.5, depth-1 clone)
- Build flags (all builds): `WITH_LIBSODIUM=OFF`, `ENABLE_WS=OFF`,
  `ENABLE_DRAFTS=OFF`, Release

## 1. Base port build — x86_64 ✅

Standalone CMake with upstream's `build_qnx/qnx.nto.toolchain.cmake`,
no source changes needed for the library itself.

- `make` exit 0, 100% (log: `logs/build-x86_64-1.log`,
  configure: `logs/cmake-configure-x86_64.log`)
- Artifacts: `lib/libzmq.so.5.2.5`, `lib/libzmq.a`, perf tools
  (local_lat / local_thr / remote_lat / remote_thr / inproc_lat /
  inproc_thr)
- ELF: x86-64, interpreter `/usr/lib/ldqnx-64.so.2`
- Generated platform surface: `ZMQ_POLL_BASED_ON_POLL`,
  `ZMQ_IOTHREAD_POLLER_USE_POLL`, `ZMQ_HAVE_PPOLL`,
  `ZMQ_HAVE_IPC`, `ZMQ_HAVE_IFADDRS`, `ZMQ_HAVE_QNXNTO`

## 2. Guest smoke — base build (pre-transport)

Log: `logs/guest-smoke-2026-12-11.log`. Guest: QEMU x86_64.

| Tool | Endpoint | Size | Count | Result |
|---|---|---|---|---|
| inproc_lat | inproc | 64 B | 10,000 rt | **avg latency 717.832 µs** |
| local_lat + remote_lat | tcp://127.0.0.1:5555 | 64 B | 10,000 rt | **avg latency 3,062.216 µs** |
| inproc_thr | inproc | 64 B | 100,000 | **95,924 msg/s** (49.113 Mb/s) |

⚠️ These numbers are from the **base port before the `qnx://`
transport existed**, and all absolute values include QEMU TCG
emulation overhead on a shared host. They prove function. They are
**not** the D5 comparison (see §6).

## 3. Upstream test suite in guest — 27/27 PASS ✅

Tests-enabled build (`build-tests-x86_64`, `-DBUILD_TESTS=ON`,
108 test binaries; configure/build logs in `logs/`). A subset of 27
was staged into the guest and run under a 60 s/test watchdog
(`guest/stage/run_tests.sh`). Full raw log:
`logs/guest-tests-2026-12-11.log`.

**Result: 27 passed, 0 failed, 0 timeouts.**

| Subset | Count | Tests |
|---|---|---|
| inproc | 4/4 | test_pair_inproc, test_reqrep_inproc, test_inproc_connect, test_disconnect_inproc |
| tcp | 6/6 | test_pair_tcp, test_reqrep_tcp, test_reqrep_device, test_stream, test_tcp_accept_filter, test_bind_after_connect_tcp |
| ipc | 4/4 | test_pair_ipc, test_reqrep_ipc, test_ipc_wildcard, test_rebind_ipc |
| common | 13/13 | test_hwm, test_sockopt_hwm, test_router_mandatory, test_probe_router, test_spec_req, test_spec_rep, test_spec_dealer, test_spec_router, test_spec_pushpull, test_ctx_options, test_ctx_destroy, test_term_endpoint, test_proxy |

The ipc subset passing demonstrates AF_UNIX IPC works on QNX 8.0
under this build (`ZMQ_HAVE_IPC`).

**Wave-3 addendum (2026-12-12):** the full set of 94 `test_*`
binaries was staged and run — **88 PASS, 4 SKIP (fuzzers,
rc=77), 2 FAIL**, both failures guest-environment issues in
other transports (IPC unbind ENOENT; UDP sendto EACCES), and
`test_system` passing once the shell fd limit is raised. Full
accounting in §6 (wave 3) and
`logs/guest-tests-all-wave3-2026-12-12.log`.

## 4. aarch64le cross-build — build ✅, execution not performed

- Build dir `build-aarch64le`, same CMake method with
  `-DCMAKE_SYSTEM_PROCESSOR=aarch64le`; `make` exit 0, 100%
  (logs: `logs/cmake-configure-aarch64le.log`,
  `logs/build-aarch64le.log`)
- Toolchain quirk found: upstream toolchain derives
  `nto${PROCESSOR}-ar` = `ntoaarch64le-ar`, but SDP 8.0 ships
  `ntoaarch64-ar`; `CMAKE_AR` / `CMAKE_RANLIB` were overridden on
  the command line to resolve this
- Artifacts verified: `lib/libzmq.so.5.2.5` = ELF 64-bit ARM
  aarch64 (dynamically linked), `lib/libzmq.a`, perf tools
- **Execution: not performed.** The free SDP cannot build an
  aarch64 QEMU guest image (no aarch64 startup — the same
  constraint the BearSSL entry documented). aarch64le is
  build-verified only.

## 5. `qnx://` transport — guest suite ALL PASS ✅

Implementation inside libzmq v4.3.5 (`src/libzmq/src/`):
`qnx_transport.hpp/.cpp`, `qnx_address.hpp/.cpp`,
`qnx_engine.hpp/.cpp`, `qnx_listener.hpp/.cpp`,
`qnx_connecter.hpp/.cpp`; dispatch in `address.*`,
`socket_base.cpp`, `session_base.cpp`; `ZMQ_QNX_PRIORITY`
(option id 125, range −1..255); `ZMQ_HAVE_QNX_TRANSPORT` defined
by CMake when `CMAKE_SYSTEM_NAME=QNX`. x86_64 build exit 0.

Test: `tests/test_qnx_transport.cpp`, QNX 8.0 x86_64 guest.
Log: `logs/test_qnx_transport-2026-12-11.log`.

| Case | Content | Result |
|---|---|---|
| 1 | PAIR ping-pong + 3-part multipart + `ZMQ_QNX_PRIORITY` set/get | PASS |
| 2 | REQ/REP, two round trips | PASS |
| 3 | ROUTER/DEALER with routing id `dealer-A` | PASS |
| 4 | Peer `kill -9` → `ZMQ_EVENT_DISCONNECTED` on survivor | PASS |
| 5 | PUB/SUB topic filtering, two subscribers (added 2026-12-12; found and fixed a real subscription bug — §6 wave 3) | PASS |

Test exits 0 (clean `zmq_ctx_term`, no hang).

Supporting evidence — primitives probe (`probe/probe_qnx.c`,
plain QNX C, log: `logs/probe_qnx-primitives-2026-12-11.log`):
the full HELLO→READY handshake over a per-connection channel,
`MsgSendv` data frames with the engine's exact iov pattern, and
`_PULSE_CODE_DISCONNECT` (code −33) on peer `kill -9` all work
outside libzmq. Also measured: `ChannelDestroy` **does** unblock
a thread blocked in `MsgReceive` (returns 0) even while a peer
coid is attached.

### Notable debugging record (kept, not hidden)

The first transport run passed no data. Root cause: a fresh
session pipe starts with its reader marked active, so the
socket-side `flush()` never emits `activate_read` until the
reader has once tried to read and found nothing;
`qnx_engine_t::plug()` was missing the initial `restart_output()`
call that arms this path (`udp_engine_t::plug()` does it). Fixed;
all temporary instrumentation removed (library size back to
1,150,456 bytes).

### Observation (origin undetermined)

When a peer process dies, a short 3-byte message (first bytes
`16 01 00`) arrives on the data channel immediately before the
disconnect pulse. The engine rejects unknown types with
`MsgError(EPROTO)` and continues, so it is harmless; whether it
comes from the kernel or the runtime was not determined.

## 6. D5 benchmarks — ✅ MEASURED (2026-12-11)

Transport build (`build-tests-x86_64`), all runs back-to-back
in one guest session. Latency: upstream `local_lat`/`remote_lat`,
10,000 round trips. Throughput: `local_thr`/`remote_thr`,
100,000 messages. Priority demo: `bench/bench_qnx_prio`
(PAIR echo in the applications' main threads, 64 B, 2,000
round trips) with two CPU-saturating hog processes on the
2-vCPU guest. Harness: `guest/stage/run_bench.sh`. Raw log:
`logs/benchmark-d5-2026-12-11.log`.

⚠️ **All absolute values include QEMU TCG emulation overhead
on a shared host** (other lines were running on the host
during the session). Only the comparison between transports —
measured back-to-back under identical guest conditions — is
meaningful.

### Latency (average round trip, 10,000 rt)

| Transport | 64 B | 1 KiB |
|---|---|---|
| `inproc://` | 651.301 µs | 711.505 µs |
| `tcp://127.0.0.1` | 2,477.952 µs | 2,530.093 µs |
| **`qnx://`** | **2,118.952 µs** | **2,143.286 µs** |

`qnx://` beats TCP loopback by **14.5 %** (64 B) and
**15.3 %** (1 KiB). inproc stays fastest — it crosses no
kernel boundary, so it is a reference point, not a competitor.

### Throughput (100,000 messages, one-way stream)

| Transport | 64 B | 1 KiB |
|---|---|---|
| `inproc://` | 101,881 msg/s (52.163 Mb/s) | 93,779 msg/s (768.238 Mb/s) |
| `tcp://127.0.0.1` | 35,362 msg/s (18.106 Mb/s) | 5,184 msg/s (42.469 Mb/s) |
| **`qnx://`** | **2,780 msg/s (1.424 Mb/s)** | **2,886 msg/s (23.649 Mb/s)** |

**`qnx://` loses throughput, clearly**: 12.7× slower than TCP
at 64 B, 1.8× slower at 1 KiB. Root cause is the design, not
the measurement: the engine's output path issues **one
synchronous `MsgSendv` per frame**, and Neutrino `MsgSend` is
a rendezvous — the sender stays blocked until the receiver
has taken the data and replied. A one-way stream therefore
degenerates into back-to-back round trips (≈ 1 / 2,780 ≈
360 µs per message, the same scale as the latency figures
above): no pipelining, no batching. TCP streams through
kernel buffers and does not pay this. Closing the gap would
take a copy-decoupled output path (reply-early buffering on
the reader side, frame coalescing); that is future work, not
implemented here. As built, `qnx://` buys **latency,
disconnect semantics and the priority structure** — not
streaming throughput.

### Priority-under-load demo (`qnx://` PAIR, 64 B, 2,000 rt)

| Configuration | min | avg | p50 | p99 | max |
|---|---|---|---|---|---|
| No hogs, no priority | 2,734 µs | 4,283 µs | 3,283 µs | 21,552 µs | 57,361 µs |
| 2 hogs, no priority | 38,951 µs | 72,062 µs | 75,060 µs | 123,483 µs | 169,668 µs |
| 2 hogs, `ZMQ_QNX_PRIORITY=30` | 40,459 µs | 71,412 µs | 75,017 µs | 113,971 µs | 165,635 µs |

Two hogs inflate average latency ~17×. **`ZMQ_QNX_PRIORITY`
did not materially help as measured** (avg 71,412 vs
72,062 µs; the small p99 difference is within this
environment's noise). Analysis: the option pins the
transport's *reader threads*, but in this harness the echo
path runs through the applications' *main threads*
(`zmq_recv`/`zmq_send` in `bench_qnx_prio`), which remain at
the default priority and are timeshared against the hogs —
the reader threads were not the contended resource. (The
demo baseline, 4,283 µs avg, is likewise higher than the
`local_lat` figure of 2,119 µs because the echo runs in
application threads.) Conclusion, printed as measured: the
option alone does not protect an application whose own
threads are starved; it has to be paired with
application-thread priority to show an effect.

### Wave 2 — pipelined output path (measured 2026-12-11, later session)

The output path was rebuilt to close the throughput gap above
(design and rationale: DESIGN.md §4.5). Same harness, same
conditions, fresh guest session; raw log
`logs/benchmark-d5-wave2-2026-12-11.log`. The transport suite
was re-run against the new engine before and after the
shutdown fix described below and is **ALL PASS** both times
(`logs/test_qnx_transport-wave2-2026-12-11.log`).

Latency (average round trip, 10,000 rt):

| Transport | 64 B | 1 KiB |
|---|---|---|
| `inproc://` | 765.181 µs | 619.388 µs |
| `tcp://127.0.0.1` | 2,573.134 µs | 2,556.209 µs |
| **`qnx://`** | **2,384.564 µs** | **2,643.784 µs** |

`qnx://` beats TCP loopback by **7.3 %** at 64 B; at 1 KiB it
trails by 3.4 % **in this session**. Absolute values drift
between sessions on this shared host (the inproc reference
alone moved between 619 and 1,091 µs across the day's runs),
so the 1 KiB delta is inside the observed drift; by
construction the lone-frame path is byte-identical to wave 1
(a frame that is alone in the send queue keeps the DATA form),
so no latency mechanism changed.

Throughput (100,000 messages, one-way stream):

| Transport | 64 B | 1 KiB |
|---|---|---|
| `inproc://` | 97,478 msg/s (49.909 Mb/s) | 85,079 msg/s (696.967 Mb/s) |
| `tcp://127.0.0.1` | 33,592 msg/s (17.199 Mb/s) | 5,105 msg/s (41.823 Mb/s) |
| **`qnx://`** | **13,161 msg/s (6.739 Mb/s)** | **11,500 msg/s (94.213 Mb/s)** |

**Improvement over wave 1: 4.7× at 64 B, 4.0× at 1 KiB.**
At 1 KiB `qnx://` now **beats TCP loopback 2.3×**; at 64 B it
still trails (13,161 vs 33,592 msg/s). What remains is the
per-batch cost: one rendezvous scheduling round trip per
≤32 frames plus a reader that copies every frame into its
handoff queue before replying once per batch.

Priority-under-load demo (same harness): baseline avg
4,700 µs; 2 hogs avg 77,516 µs; hogs + `ZMQ_QNX_PRIORITY=30`
avg 70,595 µs. Same conclusion as wave 1: no material
protection while the application's own threads are starved.

**Bug found by the wave-2 measurement (kept, not hidden).**
The first wave-2 throughput run never completed: the sender
finished (`remote_thr` rc=0) while the receiver waited
forever for the tail of the stream. Cause: the session's
linger accounting treats a message as sent once the engine
has *pulled* it from the pipe. Wave 1's synchronous sends
made pulled == sent; the wave-2 send queue broke that
invariant — teardown reached the engine with frames still
queued, and `terminate()` stopped the sender thread and
dropped them. Fix: `terminate()` now **drains** the send
queue (and the pending slot) before stopping the sender
thread; the drain ends when the queue is empty or the
sender thread has died trying (dead peer). The tables above
are the re-run with the fix; both `qnx://` throughput runs
complete with `local_thr` rc=0.

### Wave 3 — PUB/SUB fix + scatter/gather batch send (measured 2026-12-12)

**A real transport bug, found by writing the test.** Case 5 of
`test_qnx_transport` (PUB/SUB topic filtering) was added in
this wave and failed outright: neither subscriber received
anything. Root cause: subscription messages are flagged
`msg_t` commands whose payload is the bare topic; the engine's
output path flattened them to plain frames containing just the
topic bytes, so the receiving xpub machinery never recognised
a subscription and the PUB socket matched nothing. Fix: the
output path now re-encodes subscribe/cancel messages in the
ZMTP wire form (leading 0x01/0x00 byte + topic), the form xpub
accepts from a plain data frame. The transport suite is now
**ALL PASS, 5 cases** (`logs/test_qnx_transport-wave3-2026-12-12.log`),
including the cross-filtering assertions (a subscriber only
ever sees its own topic).

**Upstream suite at full width.** All 94 `test_*` binaries
from the tests build were staged and run in the guest
(60 s watchdog each; `logs/guest-tests-all-wave3-2026-12-12.log`):
**88 PASS, 4 SKIP, 2 FAIL**. The 4 skips are the fuzzer tests
(rc=77, libzmq's skip convention — no fuzz corpus in this
build). `test_system` first failed on the guest shell's file
descriptor limit (995 sockets) and passes with
`ulimit -n 4096`, so it is counted as PASS with that setting
documented. The 2 failures are guest-environment issues in
transports this port does not touch: `test_reconnect_ivl`'s
IPC subtest fails at `zmq_unbind` with ENOENT (its TCP
IPv4/IPv6 subtests pass), and `test_zmq_poll_fd` gets EACCES
on a UDP `sendto`. Neither involves `qnx://`.

**Scatter/gather batch send: neutral, kept.** `send_batch`
no longer marshals frames into a contiguous buffer (one
allocation + full copy per batch); it emits the identical
wire bytes as a `MsgSendv` scatter/gather list (≤66 parts),
payloads sent in place. Same harness, same session
(`logs/benchmark-wave3-partial-2026-12-12.log` +
`logs/benchmark-wave3-2026-12-12.log`):

Latency (average round trip, 10,000 rt):

| Transport | 64 B | 1 KiB |
|---|---|---|
| `inproc://` | 574.773 µs | 594.502 µs |
| `tcp://127.0.0.1` | 2,592.168 µs | 3,570.899 µs |
| **`qnx://`** | **2,719.375 µs** | **3,822.152 µs** |

Throughput (100,000 messages, one-way stream):

| Transport | 64 B | 1 KiB |
|---|---|---|
| `inproc://` | 72,989 msg/s | 72,187 msg/s |
| `tcp://127.0.0.1` | 26,493 msg/s | 4,404 msg/s |
| **`qnx://`** | **12,145 msg/s** | **9,959 msg/s** |

Absolute values drifted down for every transport versus the
wave-2 session (the host was busier), so only same-session
ratios compare: at 64 B `qnx://` runs at 0.46× TCP (wave 2:
0.39×), at 1 KiB it beats TCP 2.26× (wave 2: 2.25×). The
marshalling copy was therefore **not** the residual
bottleneck — the per-batch rendezvous scheduling is, exactly
as the wave-2 text suspected. The change is kept because it
removes a copy and an allocation with no measured regression,
not because it is faster here.

Priority demo (same harness): baseline avg 4,802 µs; 2 hogs
avg 79,187 µs; hogs + `ZMQ_QNX_PRIORITY=30` avg 126,693 µs.
The option again shows no protection — this session it
measured *worse* than no priority under load. The standing
conclusion is unchanged and is not softened: priority on the
engine threads alone does not protect an application whose
own threads are starved.

The qnx-ports patch set was regenerated for the wave-3 tree
and re-verified against a pristine v4.3.5 checkout (all 21
files byte-identical; `qnx-ports-draft/PATCHES.md`).

### Wave 4 — the 2 FAILs root-caused; BATCH reply-before-enqueue (measured 2026-12-12)

**The 2 upstream-suite FAILs: causes proven, not inferred.**
Both tests were re-run and failed identically
(`logs/wave4-2026-12-12.log`), and a dedicated probe
(`tools/probe_env.c`) isolated the stack behaviour behind
each. The wave-3 text called both "guest-environment
issues"; the precise causes are QNX stack semantics that
differ from Linux, and neither yields to a guest-environment
setting — so the suite count stays **88 PASS, 4 SKIP,
2 FAIL**, now with the causes on record:

- `test_reconnect_ivl` (IPC subtest), `zmq_unbind` →
  **ENOENT**. The test's endpoint is a *relative* path
  (`ipc://tmpXXXXXX/ipc`, from `mkdtemp` in the cwd).
  libzmq's bind stores the endpoint key from the listener's
  `get_local_address()`, which is built from
  `getsockname()`. The probe shows QNX's `getsockname()` on
  an AF_UNIX socket returns the **canonicalised absolute
  path** (bound as `tmpPRBDIR/ipc`, reported as
  `/data/var/tmp/probe/tmpPRBDIR/ipc` — cwd *and* the
  `/tmp` → `/data/var/tmp` symlink resolved), where Linux
  returns the path as bound. `zmq_unbind` looks the literal
  relative string up in the endpoint map, misses, and
  returns ENOENT. No guest setting (cwd, filesystem layout,
  permissions) can make the two strings agree — the
  canonical form is always absolute — so there is no
  environment-side fix; the remedy would be a libzmq-side
  canonicalisation patch, which is code-side and was out of
  scope for this wave. The close path is unaffected
  (`test_rebind_ipc`, which closes instead of unbinding,
  passes).
- `test_zmq_poll_fd`, UDP `sendto` → **EACCES**. The test
  sends to the address returned by `getsockname()` on a
  socket bound to `INADDR_ANY`, i.e. destination
  **0.0.0.0**. The probe shows QNX's io-pkt stack rejects
  that with EACCES (0.0.0.0 is treated as a broadcast-class
  destination, which requires `SO_BROADCAST` — the test
  does not set it), while the identical datagram addressed
  to 127.0.0.1 is delivered and received. Linux instead
  routes 0.0.0.0 to the local host. `sysctl net.inet` on
  the guest exposes no knob for this. No environment-side
  fix exists.

**The optimisation: BATCH path replies before enqueueing.**
The reader loop's BATCH branch was restructured into three
passes over the received container: (1) validate the
container with the identical bounds checks, recording each
frame's slice — malformed batches still get `MsgError`
EPROTO before any reply; (2) `MsgReply` immediately — at
that point every byte the sender sent is already in the
reader's local buffer, so the rendezvous no longer extends
across the parse, the per-frame copies and the queueing;
(3) materialise the frames directly into the receive queue
(the previous code's intermediate `std::deque<frame_t>`
copy is gone as a consequence). Same frames, same order,
same queue-full backpressure (a following `MsgSend` simply
waits in the kernel until the loop receives it). The DATA
path and the wire format are untouched. Correctness gate:
`test_qnx_transport` with the wave-4 library is **ALL PASS**
(5 cases, including PUB/SUB).

**Measurement: incomplete — recorded as such, not spun.**
Two same-session A/B attempts were made with the wave-3
library as "old" (`logs/wave4-2026-12-12.log`):

- Session 1 (full bench minus the priority demo): old
  complete (THR `qnx://` 10,897 msg/s at 64 B, 8,311 at
  1 KiB; TCP 33,221 / 4,004). New completed the latency
  runs — `qnx://` 2,882 µs at 64 B and 2,732 µs at 1 KiB
  vs old 3,487 / 2,973 µs — and THR TCP 64 B (32,560 vs
  33,221), then stalled inside the **TCP** 1 KiB
  `local_thr` step, a code path this wave does not touch,
  and was interrupted; the `qnx://` THR steps of that run
  never executed. The TCP latency baseline also moved
  between the two runs (3,855 → 2,814 µs), so even the
  latency delta cannot be attributed to the change.
- Session 2 (THR only, host under heavy load): old
  complete (TCP 8,067; `qnx://` 4,813 at 64 B, 2,613 at
  1 KiB). The new run's console client was killed mid-run
  and the host environment (QEMU) was then lost entirely;
  the results file remains inside the guest disk image,
  unread.

**Verdict: the wave-4 throughput effect is not
established.** The change is kept — it removes measured
serial work (copies plus rendezvous time) from the
documented bottleneck path and passes the full transport
suite — but no improvement is claimed: the one paired
session that produced `qnx://` throughput for both
libraries does not exist. Re-measurement is owed whenever
the guest environment is available again; §7 keeps the
64 B gap listed as open.

The qnx-ports patch set was regenerated for the wave-4
tree and re-verified against a pristine v4.3.5 checkout
(all 21 files byte-identical; `qnx-ports-draft/PATCHES.md`).
Note the submitted PR #377 still carries the wave-3 patch
set; the wave-4 set is local only.

### Wave 5 — IPC unbind canonicalisation patch (implemented and guest-verified 2026-12-13)

The wave-4 text said the remedy for the `test_reconnect_ivl`
IPC failure "would be a libzmq-side canonicalisation patch,
which is code-side and was out of scope for this wave."
Wave 5 implements exactly that patch, following the
existing `resolve_tcp_addr` precedent in the same function:

- `src/socket_base.cpp` / `src/socket_base.hpp`: new
  `socket_base_t::resolve_ipc_addr`, called from
  `term_endpoint` for the `ipc` protocol. When the literal
  endpoint string misses in the endpoints map, the path is
  canonicalised the way QNX's `getsockname()` reports it:
  `realpath()` first (the socket file still exists at
  unbind time), with a cwd-join fallback if the file is
  already gone. Abstract sockets (`@name`) are untouched.
  When the literal lookup succeeds — always the case on
  Linux, where `getsockname()` returns the path as bound —
  the new code never runs, so behaviour elsewhere is
  unchanged.

**Status: measured 2026-12-13.** The user gave the
explicit go-ahead to build and run this source tree, and
the owed verification was executed end to end: rebuild of
`build-tests-x86_64` (exit 0;
`logs/build-tests-wave5-2026-12-13.log`), restage of
`guest/stage3`, and a full-suite re-run in the guest
(`logs/guest-tests-all-wave5-2026-12-13.log`):

**89 PASS, 4 SKIP, 1 FAIL** — up from the wave-4 figure of
88 PASS, 4 SKIP, 2 FAIL. `test_reconnect_ivl` now passes
all three subtests, including `test_reconnect_ivl_ipc`
(the `zmq_unbind` ENOENT is gone). The 4 skips are the
fuzzers (rc=77), as before. The one remaining failure is
`test_zmq_poll_fd` (UDP `sendto` to 0.0.0.0 → EACCES), the
io-pkt stack behaviour root-caused in wave 4, which this
patch does not touch and for which no library-side remedy
exists. `test_system` passes in this run under the same
documented setting as waves 3/4 (`ulimit -n 4096` in the
run shell). A standalone repro run before the suite also
confirmed the mechanism in isolation: `ZMQ_LAST_ENDPOINT`
returns `ipc:///data/zmqtests/tmpXXXXXX/ipc` while
`realpath()` of the bound relative path produces exactly
the path component of that key, and the literal
`zmq_unbind` then succeeds.

The qnx-ports patch set has been regenerated for this
change (patch 0002 gains `src/socket_base.hpp` and the
extended `src/socket_base.cpp` hunk; 22 files total) and
re-verified against a pristine v4.3.5 checkout — all 22
files byte-identical (`qnx-ports-draft/PATCHES.md`). PR
#377 still carries the wave-3 set.

## 7. Not measured / not done (honest list)

- `qnx://` streaming throughput at 64 B still trails TCP
  loopback after wave 3 (§6). Wave 4 (§6) restructured the
  reader side's reply-after-copy, but its throughput effect
  is **not established** — the paired re-measurement was
  lost with the guest environment and is still owed; the
  per-batch rendezvous scheduling gap remains regardless
- aarch64le execution — not possible with the free SDP (§4)
- CURVE / libsodium — not ported; build is `WITH_LIBSODIUM=OFF`
- WebSocket transport — builds, not guest-tested
- Real hardware — all validation is QEMU x86_64 guest
- D6 one-command `build-qnx.sh` — not yet written
- D8 CODELAB.md — written 2026-12-12 (from the recorded logs;
  not a re-execution)
- qnx-ports PR — submitted 2026-12-12:
  https://github.com/qnx-ports/build-files/pull/377 (see
  `qnx-ports-draft/`)
- Wave-5 IPC unbind patch (§6): guest-verified
  2026-12-13 — suite is now **89 PASS, 4 SKIP, 1 FAIL**;
  patch set regenerated and re-verified (22 files). The
  remaining FAIL, `test_zmq_poll_fd`, is the wave-4
  io-pkt EACCES case with no library-side remedy
