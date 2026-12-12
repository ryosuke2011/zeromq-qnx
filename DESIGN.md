# ZeroMQ on QNX 8.0 — Port + Native QNX IPC Transport

**Project**: libzmq 4.3.5 ported to QNX Neutrino RTOS 8.0, plus a new
first-class ZeroMQ transport — `qnx://` — implemented on QNX native
message passing (channels, `MsgSend`/`MsgReceive`, pulses, the global
name namespace) instead of TCP sockets.

**Category**: Open-Source Contribution & Ports (QNX Global Hackathon)
**Deadline**: 2026-12-16 04:00 JST
**Status**: design frozen 2026-12-11; see PROGRESS.md for execution state.

---

## 1. Why ZeroMQ is the right subject (題材の格)

The previous entry in this category (a TLS library port) lost on
subject weight: a small, quiet upstream. ZeroMQ is the opposite:

- **Infrastructure-grade upstream.** libzmq is the messaging substrate
  underneath finance feeds, IoT fleets, robotics middleware (the
  ZeroMQ RMW layer for ROS 2), Jupyter kernels, and countless internal
  service meshes. It is actively maintained, MPL-2.0 licensed, and has
  a formal protocol family (ZMTP, ZMTP/3.1, ZAP, ZMTP heartbeats).
- **It is a *systems* library.** Porting it exercises exactly what QNX
  judges can verify: pollers, signalers, threads, IPC, name services,
  real-time scheduling. Every porting decision is observable in guest
  test output, not in prose.
- **The gap is real.** Upstream ships a `build_qnx/` skeleton (a QNX
  build-system wrapper around CMake, last touched for 4.3.4) and one
  `ZMQ_HAVE_QNXNTO` ifdef — but no maintained QNX build, no QNX CI,
  and **no transport that uses QNX for what QNX is**: the fastest,
  priority-inheriting, death-detecting IPC in any RTOS. On QNX today,
  two processes talking ZeroMQ pay for a full TCP loopback stack.
  This project removes that.

## 2. What we ship

| # | Deliverable | New code |
|---|---|---|
| D1 | libzmq 4.3.5 cross-built for QNX 8.0 x86_64 **and aarch64le**, via a maintained CMake toolchain + patch set | build system, patches |
| D2 | **`qnx://` transport**: `qnx_address`, `qnx_engine`, `qnx_listener`, `qnx_connecter` inside libzmq, wired into `socket_base` protocol dispatch and the options system | ~1,500–2,500 lines C++ |
| D3 | New socket options: `ZMQ_QNX_PRIORITY` (reader-thread priority for the engine), documented in `doc/` man-page style | options plumbing |
| D4 | Upstream test-suite results **in the QNX guest** (inproc/tcp/ipc subsets) + new `tests/test_qnx_transport.cpp` (pair, pub/sub, req/rep, router/dealer over `qnx://`, peer-death detection) | test code |
| D5 | Benchmarks in guest: `qnx://` vs `tcp://127.0.0.1` vs `inproc://` latency & throughput (`perf/local_lat`, `perf/local_thr`), plus a priority-under-load latency demo | bench harness — **✅ measured 2026-12-11; see RESULTS.md §6 (latency win vs TCP, throughput loss, both printed)** |
| D6 | One-command reproducibility: `build-qnx.sh` = fetch → verify → patch → cross-build → boot guest → deploy → run tests → collect logs into `logs/` | scripts — **⏳ script not yet written; steps are recorded in PROGRESS.md and currently run manually** |
| D7 | qnx-ports/build-files port (recursive-Makefile style, mirroring upstream `build_qnx/`) + pull request to the official qnx-ports repo | port files — **📝 draft prepared in `qnx-ports-draft/`; PR not submitted** |
| D8 | CODELAB.md: step-by-step reproduction (SDP setup traps, sshd segfault workaround, console+curl file transfer, transport internals tour) | docs — **✅ written 2026-12-12** |

Explicit non-goals: CURVE security (libsodium is not ported; the build
documents `WITH_LIBSODIUM=OFF` and the `qnx://` transport inherits
ZMTP-level mechanisms only — stated honestly, not hidden), WebSocket
transport validation (builds, not guest-tested), real hardware
(QEMU x86_64 guest is the reference target; aarch64le is build-verified).

## 3. The port (D1) — engineering content

Upstream's `build_qnx/qnx.nto.toolchain.cmake` is the starting point,
not the answer: it targets the QNX *image-build* recursion system and
predates SDP 8.0 practice in this repo. Our toolchain:

- `qcc -Vgcc_ntox86_64` / `-Vgcc_ntoaarch64le` via a standalone CMake
  toolchain file (`tools/qnx800.toolchain.cmake`), usable outside the
  QNX build system: `cmake -DCMAKE_TOOLCHAIN_FILE=... -DWITH_LIBSODIUM=OFF`.
- CMake feature probes decide the platform surface; expected QNX 8.0
  outcomes (to be confirmed by probe logs in `logs/`):
  - Poller: `ZMQ_POLL_BASED_ON_POLL` (no epoll/kqueue assumption).
  - Signaler: socketpair (no eventfd dependency).
  - `ZMQ_HAVE_QNXNTO` defined via `builds/cmake/platform.hpp.in`.
  - IPC transport: AF_UNIX available → `ZMQ_HAVE_IPC` on; `SO_PEERCRED`
    code paths must compile to their guarded fallbacks.
- Every source change is a numbered patch in `patches/` with a header
  explaining the QNX fact that forces it (the BearSSL entry's
  root-cause write-ups were its most praised content; same discipline).
  Target: the patch set stays small enough to submit upstream.

## 4. The `qnx://` transport (D2) — the core original work

### 4.1 Endpoint semantics

```
zmq_bind   (s, "qnx://ctrl-bus");     // server
zmq_connect(s, "qnx://ctrl-bus");     // any process on the node
```

`<name>` is registered with `name_attach(NULL, name, 0)` and is
visible at `/dev/name/local/<name>` — endpoints are discoverable with
plain `ls`, debuggable with QNX's own tooling, and namespaced exactly
like every other QNX service. (Global-namespace attach is a documented
option flag, not the default.)

### 4.2 Connection establishment

1. Client: `name_open(name)` → coid to the server's channel;
   creates its **own** channel (`ChannelCreate(_NTO_CHF_DISCONNECT)`)
   whose coordinates travel in the handshake.
2. Client → server handshake message (single `MsgSend`):
   `{type:HELLO, version, socket_type, routing_id, reply_pid/chid}`.
3. Server: creates a **dedicated per-connection channel**,
   `ConnectAttach`es back to the client's channel, and replies
   (as the `MsgReply` to HELLO) `{type:READY, socket_type,
   routing_id, pid, chid}` of that dedicated channel; the client
   then `ConnectAttach`es to it.
4. Both sides now hold: one dedicated channel (receive), one coid
   to the peer's channel (send), one reader thread blocked in
   `MsgReceive` on their channel. (Single-node scope: the node
   descriptor is always the local node; global-namespace attach is
   a documented option flag, not the default.)

### 4.3 Data plane — frame-faithful, not byte-stream

ZeroMQ is message-oriented; QNX IPC is message-oriented. The
transport maps **one ZMQ frame → one QNX message** with a 12-byte
header `{type, flags, length}` (DATA frames carry the MORE flag) —
multipart structure survives bit-exact, no ZMTP stream framing is
emulated. This is the design decision TCP cannot make and the one
that makes the transport *native* rather than a socket emulation
(the same architectural choice upstream itself made for its UDP
engine).

- **Engine model**: `qnx_engine_t : io_object_t, i_engine`, modeled
  on upstream's `udp_engine_t` (the non-fd engine), *not* on the
  fd-centric `stream_engine_base_t`. The reader thread
  `MsgReceive`s frames into a bounded handoff queue (an unreplied
  rcvid is held when the queue is full, so rendezvous itself is
  the backpressure) and pokes the I/O thread through a
  `signaler_t`; `in_event()` drains the queue into
  `session->push_msg()`. Output (wave 1): `restart_output()`
  pulls from the session and synchronously `MsgSendv`s on the
  peer coid from the I/O thread. Flow control is QNX's own
  rendezvous (a blocked `MsgSend` *is* backpressure) layered
  under ZMQ HWM accounting, which the engine still honors.
  **The output half of this model was replaced by the wave-2
  pipelined path in §4.5; the input half is unchanged.**
- **Peer death**: both sides' data channels are created with
  `_NTO_CHF_DISCONNECT`. When a peer process dies — clean exit,
  `kill -9`, crash — the surviving side receives
  `_PULSE_CODE_DISCONNECT` for that coid and the engine tears the
  session down immediately. No heartbeat timeouts, no half-open
  sockets. The test suite proves it by killing a peer mid-stream
  (D4).
- **Priority**: native QNX `MsgSend` semantics mean a blocked sender
  lends its priority to the receiving thread (priority inheritance
  is intrinsic to Neutrino IPC, absent from TCP loopback).
  `ZMQ_QNX_PRIORITY` sets the engine reader-thread priority so a
  control bus can be pinned above bulk traffic; D5 measures the
  effect under CPU saturation.
- **Reconnection**: `qnx_connecter_t` honors the standard ZMQ
  reconnect interval options against `name_open` failure — a client
  started before its server retries until the name appears, exactly
  the behavior QNX services are expected to have.

### 4.4 Where the code plugs in (upstream integration points)

| File | Change |
|---|---|
| `src/address.hpp/.cpp` | `protocol_name::qnx`, `qnx_address_t` in the resolved union |
| `src/qnx_address.hpp/.cpp` | **new** — endpoint parse/validate |
| `src/qnx_engine.hpp/.cpp` | **new** — i_engine implementation, reader thread, handshake |
| `src/qnx_listener.hpp/.cpp` | **new** — `name_attach`, accept loop (own thread + signaler), engine factory |
| `src/qnx_connecter.hpp/.cpp` | **new** — `name_open`, reconnect backoff, engine factory |
| `src/socket_base.cpp` | bind/connect dispatch for `qnx` (mirroring the tipc/vmci blocks) |
| `src/options.hpp/.cpp`, `include/zmq.h` | `ZMQ_QNX_PRIORITY` option id + get/set plumbing |
| `src/CMakeLists.txt` | sources + `ZMQ_HAVE_QNX_TRANSPORT` gating on `ZMQ_HAVE_QNXNTO` |
| `tests/test_qnx_transport.cpp` | **new** upstream-style test |

### 4.5 Wave-2 output path — pipelining without breaking rendezvous

Wave 1's output was one synchronous `MsgSendv` per frame,
issued by the I/O thread: correct, and slow (RESULTS.md §6:
2,780 msg/s at 64 B — a one-way stream degenerated into
back-to-back round trips). Wave 2 changes only the output
half; frame-faithfulness on the wire and the whole input
half are untouched.

Chosen design, and why:

- **Dedicated sender thread + bounded send queue (1,024
  frames).** `restart_output()` (I/O thread) now copies
  frames from the session pipe into the queue and returns;
  the sender thread performs the rendezvous. This decouples
  the I/O thread from rendezvous latency and lets frames
  accumulate for batching. When the queue is full the I/O
  thread holds one pulled frame in a pending slot and stops
  pulling — the session pipe's HWM accounting becomes the
  backpressure — and the sender thread pokes the I/O thread
  through the existing signaler when it frees space.
- **Frame coalescing (BATCH message).** The sender thread
  gathers whatever is already queued — up to 32 frames or
  64 KiB of payload — into one BATCH message (12-byte header
  plus a payload of frame count and per-frame
  `{flags, length}` entries). It never waits to fill a
  batch, and a lone queued frame is sent in the wave-1 DATA
  form, so request/reply latency keeps the exact wave-1
  path. The receiver splits the container back into
  individual frames and enqueues them in order before
  replying once: boundaries and MORE bits are bit-exact, so
  the session sees the same frame stream as with DATA
  messages. One rendezvous now carries up to 32 frames.
- **Flow control = the two bounded queues.** No separate
  credit protocol was needed: the send queue (1,024) plus
  the receive queue (256) bound the frames in flight, and a
  full receive queue makes the reader hold the rcvid, which
  blocks the peer's sender in rendezvous — the wave-1
  backpressure, preserved end to end.
- **Sender stop without signals.** A thread blocked in
  `MsgSendv` is released by `ConnectDetach` on its coid (the
  pending send fails with EBADF) — measured, not assumed:
  `probe/probe_send_unblock.c`,
  `logs/probe_send_unblock-2026-12-11.log`. (A
  `pthread_kill`/SIGUSR1 fallback also works but was
  rejected: libzmq worker threads run under the context's
  signal mask, and a library has no business installing
  process-wide handlers.)
- **The drain rule (the invariant wave 2 first broke).**
  The session's linger accounting treats a message as sent
  once the engine pulls it from the pipe; wave 1's
  synchronous sends made pulled == sent. With a queue in
  between, `terminate()` must drain the queue (and the
  pending slot) before stopping the sender thread, or a
  closing sender silently drops its tail — exactly what
  the first wave-2 benchmark run caught, when the receiver
  waited forever for the stream's tail. The drain ends
  when the queue is empty or the sender thread has died
  on a dead peer.

Measured outcome (RESULTS.md §6): throughput 13,161 /
11,500 msg/s at 64 B / 1 KiB (from 2,780 / 2,886) — ahead
of TCP loopback at 1 KiB, still behind at 64 B; latency
unchanged in mechanism and still ahead of TCP at 64 B.

## 5. Verification plan (all inside the QNX guest)

Guest: QEMU x86_64 per `qnx-bearssl/CODELAB.md` ch.2 (user-net,
serial console, sshd is broken upstream — file transfer is
console + guest `curl` from a host `http.server`; detach with
`nohup ... &`, there is no `setsid`).

1. **Smoke**: `perf/local_lat qnx://smoke 64 1000` round-trip.
2. **Upstream suite**: build with tests; run the inproc/tcp/ipc
   subsets (`test_pair_*`, `test_reqrep_*`, `test_hwm`,
   `test_router_*`, `test_ctx_*` …). Pass/fail recorded raw in
   `logs/`; failures triaged into patches or documented QNX facts.
3. **Transport suite**: `test_qnx_transport` — pair ping-pong,
   pub/sub fan-out, req/rep, router/dealer routing-id behavior,
   multipart integrity, and **peer-death**: kill the client
   mid-stream, assert the server session is gone within a bounded
   time via the disconnect pulse.
4. **Benchmarks** (D5): 64 B and 1 KiB messages —
   latency (µs, local_lat) and throughput (msg/s, local_thr) for
   `inproc://`, `tcp://127.0.0.1`, `qnx://`; plus the priority
   demo: latency histogram of a `qnx://` control pair while 2
   CPU-saturating threads run, with and without
   `ZMQ_QNX_PRIORITY`. Numbers published as measured — if `qnx://`
   loses somewhere, the loss is printed and analyzed, not hidden.
   **Status (2026-12-11): run.** `qnx://` latency beats TCP
   loopback by ~15 % at both sizes; `qnx://` throughput loses
   (2,780 vs 35,362 msg/s at 64 B — synchronous `MsgSendv`
   rendezvous per frame); the priority demo showed no material
   effect from `ZMQ_QNX_PRIORITY` alone under application-thread
   starvation. Full tables and analysis: RESULTS.md §6, raw log
   `logs/benchmark-d5-2026-12-11.log`. **Wave 2 (same day):**
   the pipelined output path (§4.5) was implemented and
   re-measured in a fresh session — throughput 13,161 /
   11,500 msg/s at 64 B / 1 KiB (from 2,780 / 2,886), ahead
   of TCP at 1 KiB and still behind at 64 B; latency ahead
   of TCP at 64 B, level at 1 KiB within session drift; the
   transport suite still passes. RESULTS.md §6, raw log
   `logs/benchmark-d5-wave2-2026-12-11.log`.
5. **aarch64le**: cross-build only (`file` output + link log),
   closing the single-arch gap the previous entry was scored down for.

## 6. Scoring map — how each rubric quarter is earned

| Criterion (25 each) | Earned by |
|---|---|
| **Technological Implementation** | A working industrial library port (D1) **plus** ~2k lines of new transport engineering inside upstream's own architecture (D2, §4.4), two architectures, upstream tests green in-guest (D4). Directly answers the previous entry's W1 (delta too small) and W3 (no QNX-specific API). |
| **Design** | Frame-faithful mapping (§4.3) instead of socket emulation; endpoints in the QNX name namespace; one-command reproducibility (D6); architecture documented here and in CODELAB (D8). |
| **Potential Impact** | ZeroMQ is deployed infrastructure; QNX owns automotive/industrial control. A native transport makes ZMQ a credible hard-RT IPC layer on QNX — priority inheritance + instant death detection are purchasing criteria in that world, not trivia. qnx-ports PR (D7) leaves the port where QNX developers actually look. |
| **Innovation & AI Creativity** | First ZeroMQ transport on native Neutrino message passing (upstream has tcp/ipc/inproc/tipc/vmci/udp/ws — no QNX IPC). Priority-preserving pub/sub and pulse-based peer-death are QNX-only capabilities no socket transport can offer. |

Cross-award reach: the transport is also a direct bid for
**Best use of QNX-specific Technologies** (channels, pulses,
name_attach, priority inheritance — the QNX API surface *is* the
product), which the previous entry could not contest at all.

## 7. Risks and honest limits

- **libzmq I/O-thread model vs. blocking MsgReceive**: mitigated by
  the reader-thread + signaler pattern (§4.3), the same pattern
  upstream uses for non-pollable sources.
- **Handshake scope**: qnx:// peers are both this build of libzmq;
  no ZMTP wire compat is claimed (documented, like UDP engine's
  custom framing). ZAP/CURVE are out of scope (§2).
- **Guest-only validation** on x86_64; aarch64le is build-verified
  only. Stated plainly in the submission.
- **Schedule**: deadline 2026-12-16 04:00 JST. The port (D1) lands
  first so that even a descoped transport still leaves a submittable
  entry; the transport is developed against the frozen design above.
