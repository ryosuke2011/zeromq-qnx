# PROGRESS — ZeroMQ QNX port + qnx:// transport

## 2026-12-11 10:4x JST — start

- Read the competitive analysis (ch. 4): Ports leaders are otel-qnx (89)
  and Eclipse Kuksa (88). The losing pattern to avoid: tiny port delta,
  zero QNX-specific code, weak subject. DESIGN.md written to answer all
  three: ZeroMQ (infrastructure-grade subject), a native MsgSend-based
  `qnx://` transport (~2k lines of new code inside libzmq), guest-run
  upstream tests + benchmarks, aarch64le build, qnx-ports PR.
- libzmq v4.3.5 cloned to `src/libzmq` (depth 1, tag v4.3.5).
  Findings: upstream ships `build_qnx/` (QNX build-system wrapper +
  CMake toolchain, 4.3.4-era) and defines `ZMQ_HAVE_QNXNTO` in
  `builds/cmake/platform.hpp.in`, but has no maintained standalone
  QNX build and no QNX-native transport. New transports plug into
  `socket_base.cpp` dispatch + `address` protocol union; non-fd
  engines (udp/raw) are the model for the qnx engine.
- Environment: SDP 8.0 at ~/qnx800, license in place. QEMU guest not
  currently running (boot per qnx-bearssl/CODELAB.md ch.2 when needed).
- Next: cross-build libzmq for x86_64 with the CMake toolchain.

## 2026-12-11 10:5x JST — base port builds clean; guest smoke PASSED

- **Build method (recorded per DESIGN D1)**: standalone CMake with
  upstream's toolchain file, no source changes needed for the library:
  `source ~/qnx800/qnxsdp-env.sh`, then in `src/libzmq/build-x86_64`:
  `cmake .. -DCMAKE_TOOLCHAIN_FILE=../build_qnx/qnx.nto.toolchain.cmake
  -DCMAKE_SYSTEM_PROCESSOR=x86_64 -DCMAKE_BUILD_TYPE=Release
  -DWITH_LIBSODIUM=OFF -DENABLE_WS=OFF -DENABLE_DRAFTS=OFF`
  → `make -j` = **exit 0, 100%** (log: logs/build-x86_64-1.log,
  configure: logs/cmake-configure-x86_64.log).
- Generated platform.hpp is sane for QNX 8.0: `ZMQ_POLL_BASED_ON_POLL`,
  `ZMQ_IOTHREAD_POLLER_USE_POLL`, `ZMQ_HAVE_PPOLL`, `ZMQ_HAVE_IPC`,
  `ZMQ_HAVE_IFADDRS`, `ZMQ_HAVE_QNXNTO`. Probes that failed are
  benign (pthread_setname/pthread_setaffinity signature variants —
  libzmq falls back; atomic.h probe failed but the build used its
  fallback path successfully — worth a patch note later).
- Artifacts: `lib/libzmq.so.5.2.5` + `libzmq.a`, perf tools
  (local_lat/local_thr/remote_lat/remote_thr/inproc_lat/inproc_thr).
  ELF verified: x86-64, interpreter /usr/lib/ldqnx-64.so.2.
- **Guest run** (QEMU booted per CODELAB ch.2; files staged in
  guest/stage/, served by host http.server:8899, fetched by guest
  curl to /data/zmq): full log in logs/guest-smoke-2026-12-11.log.
  - inproc_lat 64B×10000 → avg latency 717.8 µs ✅
  - tcp://127.0.0.1 local_lat/remote_lat 64B×10000 → pair completed,
    avg latency 3062.2 µs ✅
  - inproc_thr 64B×100000 → 95,924 msg/s ✅
  Absolute numbers include QEMU emulation overhead; function proven.
- Guest and host http.server left running for the next steps.
- **Next**: (1) build with upstream tests enabled and run the
  inproc/tcp/ipc subsets in the guest; (2) aarch64le cross-build;
  (3) implement the qnx:// transport per DESIGN §4 (qnx_address /
  qnx_engine / qnx_listener / qnx_connecter + ZMQ_QNX_PRIORITY),
  starting from socket_base.cpp dispatch and the udp_engine model.

## 2026-12-11 11:5x JST — upstream tests 27/27 PASS in guest; aarch64le build OK

- **(1) Upstream tests (DONE)**: separate build dir
  `src/libzmq/build-tests-x86_64`, same flags as the base build plus
  `-DBUILD_TESTS=ON` → make exit 0, 108 test binaries
  (configure: logs/cmake-configure-tests-x86_64.log,
  build: logs/build-tests-x86_64.log). Subset of 27 tests staged via
  guest/stage/ + http.server, fetched by guest curl to
  /data/zmqtests, run under a 60 s/test watchdog
  (guest/stage/run_tests.sh). **Result: 27 passed, 0 failed,
  0 timeouts** (full raw log: logs/guest-tests-2026-12-11.log).
  - inproc (4/4): test_pair_inproc, test_reqrep_inproc,
    test_inproc_connect, test_disconnect_inproc
  - tcp (6/6): test_pair_tcp, test_reqrep_tcp, test_reqrep_device,
    test_stream, test_tcp_accept_filter, test_bind_after_connect_tcp
  - ipc (4/4): test_pair_ipc, test_reqrep_ipc, test_ipc_wildcard,
    test_rebind_ipc — AF_UNIX IPC works on QNX 8.0 as probed
    (ZMQ_HAVE_IPC)
  - common (13/13): test_hwm, test_sockopt_hwm,
    test_router_mandatory, test_probe_router, test_spec_req,
    test_spec_rep, test_spec_dealer, test_spec_router,
    test_spec_pushpull, test_ctx_options, test_ctx_destroy,
    test_term_endpoint, test_proxy
- **(2) aarch64le cross-build (DONE, build-only)**: build dir
  `src/libzmq/build-aarch64le`, same CMake method with
  `-DCMAKE_SYSTEM_PROCESSOR=aarch64le`. One toolchain quirk: the
  upstream toolchain file derives `nto${PROCESSOR}-ar`, but SDP 8.0
  ships it as `ntoaarch64-ar` (the qcc variant `-Vgcc_ntoaarch64le`
  is correct as-is), so CMAKE_AR / CMAKE_RANLIB were overridden on
  the command line to `ntoaarch64-ar` / `ntoaarch64-ranlib`.
  → make exit 0, 100% (configure:
  logs/cmake-configure-aarch64le.log, build:
  logs/build-aarch64le.log). Artifacts verified:
  `lib/libzmq.so.5.2.5` = ELF 64-bit ARM aarch64 (dynamically
  linked), `lib/libzmq.a`, perf tools. **Execution not performed**:
  the free SDP cannot build an aarch64 QEMU guest image (no
  aarch64 startup, same constraint as the BearSSL entry), so
  aarch64le is build-verified only, as DESIGN §5.5 states.
- Guest and host http.server left running.
- **Next**: (3) implement the qnx:// transport per DESIGN §4
  (qnx_address / qnx_engine / qnx_listener / qnx_connecter +
  ZMQ_QNX_PRIORITY), starting from socket_base.cpp dispatch and
  the udp_engine model. Then D5 benchmarks and D7 qnx-ports PR.

## 2026-12-11 (3) — `qnx://` transport implemented and proven in-guest

- **Implementation complete** (libzmq v4.3.5 tree, `src/libzmq`):
  `src/qnx_transport.hpp/.cpp` (wire format + handshake structs),
  `src/qnx_address.hpp/.cpp`, `src/qnx_engine.hpp/.cpp`,
  `src/qnx_listener.hpp/.cpp`, `src/qnx_connecter.hpp/.cpp`;
  dispatch in `address.*`, `socket_base.cpp` (bind/connect),
  `session_base.cpp` (`start_connecting`); `ZMQ_QNX_PRIORITY`
  (option id **125**, range −1..255, reader-thread priority);
  `ZMQ_HAVE_QNX_TRANSPORT` defined by CMake when
  `CMAKE_SYSTEM_NAME=QNX`. x86_64 build exit 0.
- **Guest verification — ALL PASS** (`tests/test_qnx_transport.cpp`,
  QNX 8.0 x86_64 guest, log:
  `logs/test_qnx_transport-2026-12-11.log`):
  case 1 PAIR ping-pong + 3-part multipart + `ZMQ_QNX_PRIORITY`
  set/get; case 2 REQ/REP two round trips; case 3 ROUTER/DEALER
  with routing id `dealer-A`; case 4 peer `kill -9` →
  `ZMQ_EVENT_DISCONNECTED` observed on the survivor. Test exits 0
  (clean `zmq_ctx_term`, no hang).
- **Root cause of the first failing run** (kept for the record):
  data never flowed because `qnx_engine_t::plug()` did not make
  the initial `restart_output()` call. A fresh session pipe starts
  with its reader marked active (`pipe_t::_in_active == true`), so
  the socket-side `flush()` never emits `activate_read` until the
  reader has once tried to read and found nothing — the initial
  pull in `plug()` is what arms the notification path
  (`udp_engine_t::plug()` does exactly this; the omission was
  found by instrumenting the engine/session and by a standalone
  primitives probe). Fixed by calling `restart_output()` at the
  end of `plug()`; all temporary instrumentation has been removed
  again (library size back to 1,150,456 bytes).
- **Primitives probe** (`probe/probe_qnx.c`, plain QNX C, log:
  `logs/probe_qnx-primitives-2026-12-11.log`): the full
  HELLO→READY handshake over a per-connection channel, `MsgSendv`
  data frames with the engine's exact iov pattern, and
  `_PULSE_CODE_DISCONNECT` (code −33) on peer `kill -9` all work
  outside libzmq. Also measured: `ChannelDestroy` **does** unblock
  a thread blocked in `MsgReceive` (returns 0) even while a peer
  coid is attached.
- **Observation**: when a peer process dies, a short 3-byte
  message (first bytes `16 01 00`, sent by the dying process)
  arrives on the data channel immediately before the disconnect
  pulse. The engine rejects unknown types with `MsgError(EPROTO)`
  and continues, so it is harmless; its exact origin (kernel vs
  runtime notification) was not determined.
- **DESIGN.md updated to match the implementation** (§4.2, §4.3):
  channels are created with `_NTO_CHF_DISCONNECT` (not
  `_NTO_CHF_UNBLOCK`); the server creates a dedicated
  per-connection channel and READY carries its pid/chid; the wire
  header is 12 bytes `{type, flags, length}` (not 4); output is
  `restart_output()` + synchronous `MsgSendv` (no `out_event`);
  disconnect detection applies to both sides' channels.
- Environment notes: the host cell restarted once during this
  work (QEMU and the staging http.server were relaunched; guest
  boot under TCG emulation took ~8 min). The guest serial console
  is shared with another line's test harness, which caused long
  access contention; guest and http.server are left running.
- **Next**: D5 benchmarks (`qnx://` vs `tcp://127.0.0.1` vs
  `inproc://`), option polish, D7 qnx-ports PR.

## 2026-12-11 (4) — documentation + submission prep completed; D5 still open

- **README.md and RESULTS.md written** from the recorded logs
  only. RESULTS.md §6/§7 state plainly what is not measured:
  the D5 comparison has **not** been run, and no `qnx://`
  performance figure exists anywhere in the project. The §2
  smoke numbers are labeled as pre-transport base-build
  figures. DESIGN.md's deliverable table now carries the same
  status marks (D5/D6/D8 open, D7 draft-only).
- **Submission prep**: `qnx-submission-prep/zeromq-devpost.md`
  and `zeromq-video-script.md` added (same format as the other
  four entries); STATUS.md gained a ZeroMQ section listing its
  extra remaining work (D5 measurement, video production) on
  top of the common GitHub push / upload / Devpost submission.
  The video itself is **not** produced yet — script only.
- **D7 draft prepared** in `qnx-ports-draft/`: port Makefile +
  port README (mirroring build-files conventions), a patch-set
  **inventory** (PATCHES.md — the numbered .patch files still
  have to be generated from the working-tree diff; deliberately
  not hand-fabricated), and the PR body draft (PR.md).
  **PR not submitted.**
- **D5 benchmark run did not happen in this pass**: the pass
  was executed under a restriction that blocked running code
  from this tree (an execution-risk check on the tooling side
  requires the user's explicit go-ahead before builds/guest
  runs). All documentation work above is text-only, from logs
  already on disk. The guest (QEMU) and the staging
  http.server were left running.
- **Next**: (1) D5 benchmarks once execution is cleared —
  perf tools in the transport build, 64 B + 1 KiB, three
  transports, raw logs to `logs/`, results appended to
  RESULTS.md §6; (2) demo video production from the script;
  (3) patch-set generation + PR submission; (4) D6
  `build-qnx.sh`, D8 CODELAB.md.

## 2026-12-11 (5) — D5 measured; patches generated; video produced

- **User go-ahead obtained** (explicit, 2026-12-11 13:07 JST)
  for builds/guest runs from this tree; the D5 pass proceeded
  on that basis.
- **D5 benchmarks DONE** (transport build `build-tests-x86_64`,
  one guest session, harness `guest/stage/run_bench.sh`, raw
  log `logs/benchmark-d5-2026-12-11.log`; new harness programs
  `bench/bench_qnx_prio.c` + `bench/hog.c`):
  - Latency (avg, 10,000 rt): inproc 651.301 / 711.505 µs,
    tcp 2,477.952 / 2,530.093 µs, **qnx 2,118.952 /
    2,143.286 µs** (64 B / 1 KiB) → qnx beats tcp by
    14.5 % / 15.3 %.
  - Throughput (100,000 msgs): inproc 101,881 / 93,779 msg/s,
    tcp 35,362 / 5,184 msg/s, **qnx 2,780 / 2,886 msg/s**
    → qnx loses (12.7× / 1.8×). Cause: one synchronous
    `MsgSendv` rendezvous per frame, no pipelining. Printed
    and analyzed in RESULTS.md §6 per DESIGN §5.4.
  - Priority demo (PAIR qnx://, 64 B, 2,000 rt): baseline
    avg 4,283 µs; 2 hogs avg 72,062 µs; hogs +
    `ZMQ_QNX_PRIORITY=30` avg 71,412 µs → **no material
    effect as measured** (the option pins reader threads;
    the starved resource was the application main threads).
    Printed as measured in RESULTS.md §6.
  - RESULTS.md §6/§7, README.md (D5 row, results, honest
    limits), DESIGN.md (D5 row, §5.4 status) and the Devpost
    draft now carry the measured values.
- **D7 patch set GENERATED**: `qnx-ports-draft/patches/
  0001-qnx-transport-sources.patch` (+1,456, 10 new files),
  `0002-qnx-transport-integration.patch` (+93, 7 files),
  `0003-qnx-build-and-tests.patch` (+301, 4 files). Verified:
  applied in order to a pristine v4.3.5 checkout, all 21
  files reproduce the working tree byte-for-byte.
  `qnx-ports-draft/PATCHES.md` rewritten to describe the real
  patches. **PR still not submitted.**
- **Demo video produced**: `qnx-submission-prep/videos/
  zeromq-demo.mp4` (Piper narration per
  `zeromq-video-script.md`, frames from the recorded logs
  incl. the D5 table; builder
  `qnx-submission-prep/build_zeromq_video.py`).
- **Remaining**: GitHub push, video upload, Devpost
  submission, qnx-ports PR submission; D6 `build-qnx.sh`
  and D8 CODELAB.md still open.

## 2026-12-11 (6) — wave 2: pipelined output path; D5 re-measured

- **Design** (DESIGN.md §4.5): dedicated sender thread +
  bounded send queue (1,024 frames, one pending slot on the
  I/O thread) + frame coalescing into a BATCH wire message
  (≤32 frames / ≤64 KiB, gather-what-is-queued, never wait;
  a lone frame keeps the wave-1 DATA form). Flow control is
  the two bounded queues; no credit protocol needed.
- **Sender-stop mechanism probed first**
  (`probe/probe_send_unblock.c`, log
  `logs/probe_send_unblock-2026-12-11.log`): a thread
  blocked in `MsgSendv` is released by `ConnectDetach`
  (EBADF, ≤50 ms) — adopted. SIGUSR1/EINTR also works but
  was rejected (signal-mask fragility inside libzmq).
- **Bug caught by the first wave-2 bench run**: qnx thr64
  never completed — sender exited rc=0, receiver waited
  forever for the stream tail. Root cause: session linger
  treats pulled == sent; wave 2's queue broke that, and
  `terminate()` dropped queued frames. **Fix: terminate()
  drains the send queue + pending slot before stopping the
  sender thread.** Transport suite re-run ALL PASS before
  and after the fix
  (`logs/test_qnx_transport-wave2-2026-12-11.log`).
- **D5 re-measured** (fresh session, same harness; raw log
  `logs/benchmark-d5-wave2-2026-12-11.log`):
  - Latency: qnx 2,384.564 / 2,643.784 µs vs tcp
    2,573.134 / 2,556.209 µs (64 B / 1 KiB) → qnx ahead
    7.3 % at 64 B, behind 3.4 % at 1 KiB (inside the day's
    session drift; inproc reference moved 619–1,091 µs).
  - Throughput: qnx **13,161 / 11,500 msg/s** vs wave 1's
    2,780 / 2,886 → **4.7× / 4.0×**; beats tcp at 1 KiB
    (11,500 vs 5,105), still trails at 64 B (13,161 vs
    33,592). Both qnx thr runs complete, local_thr rc=0.
  - Priority demo: baseline 4,700 µs; hogs 77,516 µs;
    hogs+prio30 70,595 µs — same conclusion as wave 1.
- RESULTS.md §6 (wave-2 subsection + bug record), §7,
  DESIGN.md §4.3/§4.5/§5, README.md and the Devpost draft
  updated with the measured values.
- **Remaining**: GitHub push, video upload, Devpost
  submission, qnx-ports PR submission; D6/D8 still open.
