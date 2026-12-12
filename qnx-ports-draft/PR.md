# PR text — qnx-ports/build-files (submitted)

**Title**: Add ZeroMQ (libzmq 4.3.5) port with native QNX `qnx://` transport

---

## Summary

This PR adds a port of **libzmq 4.3.5** for QNX 8.0 (SDP 8.0),
plus a new first-class ZeroMQ transport implemented on QNX
native message passing.

Upstream ships a 4.3.4-era build-system wrapper (`build_qnx/`)
and a single `ZMQ_HAVE_QNXNTO` ifdef, but no maintained QNX
build and no QNX-native transport: today, two QNX processes
talking ZeroMQ pay for a full TCP loopback stack. This port
fixes both halves.

### The port

- Standalone CMake build driven by the port Makefile
  (x86_64 + aarch64le). The library itself builds with zero
  source changes; one toolchain quirk is handled in the
  Makefile (upstream derives `ntoaarch64le-ar`; SDP 8.0 ships
  `ntoaarch64-ar`, so `CMAKE_AR`/`CMAKE_RANLIB` are
  overridden for aarch64le).
- Configuration: `WITH_LIBSODIUM=OFF` (libsodium is not
  ported — no CURVE), `ENABLE_WS=OFF` (WS builds but is not
  guest-tested), `ENABLE_DRAFTS=OFF`.

### The `qnx://` transport (new code, ~2k lines in libzmq)

- Endpoints are `name_attach` names (`qnx://ctrl-bus` →
  `/dev/name/local/ctrl-bus`): discoverable and debuggable
  with standard QNX tooling.
- Frame-faithful: frames travel in QNX messages with a
  12-byte header — singly (DATA form), or coalesced by the
  wave-2 pipelined output path (dedicated sender thread +
  bounded queue) into one BATCH message carrying up to 32
  already-queued frames; the receiver splits batches back
  into individual frames in order, so multipart structure
  survives bit-exact, no ZMTP stream framing emulated
  (same architectural choice as upstream's UDP engine).
- Peer death: channels are created with
  `_NTO_CHF_DISCONNECT`; a dying peer (exit, crash, `kill -9`)
  delivers `_PULSE_CODE_DISCONNECT` and the session is torn
  down immediately — no heartbeat timeouts, no half-open
  state.
- Priority inheritance is intrinsic to `MsgSend`; the new
  `ZMQ_QNX_PRIORITY` socket option (id 125) pins the engine
  reader-thread priority.
- Integration follows upstream's own extension points
  (address union, `socket_base` dispatch, session lifecycle,
  options plumbing, CMake gating on `CMAKE_SYSTEM_NAME=QNX`).

## Testing (QNX 8.0.0, QEMU x86_64 guest)

- Upstream test suite run **in the guest**: the
  inproc/tcp/ipc/common subset passes **27/27** (inproc 4/4,
  tcp 6/6, ipc 4/4, common 13/13); the full-width run of all
  94 `test_*` binaries gives **88 PASS, 4 SKIP, 2 FAIL** —
  the skips are the fuzzer tests (rc=77, no fuzz corpus in
  this build) and both failures are guest-environment issues
  in transports this port does not touch
  (`test_reconnect_ivl`'s IPC subtest fails at `zmq_unbind`
  with ENOENT; `test_zmq_poll_fd` gets EACCES on a UDP
  `sendto`). `test_system` passes once the shell fd limit is
  raised (`ulimit -n 4096`).
- New `tests/test_qnx_transport.cpp`: **5/5 ALL PASS** —
  PAIR ping-pong + 3-part multipart, REQ/REP round trips,
  ROUTER/DEALER routing-id, peer `kill -9` →
  `ZMQ_EVENT_DISCONNECTED`, PUB/SUB topic filtering
- aarch64le: cross-build succeeds (ELF verified).
  **Execution not verified** — the free SDP cannot build an
  aarch64 guest image (no aarch64 startup).

Raw logs for every figure above are available in the project
repository (RESULTS.md / logs/).

## Limitations (stated, not hidden)

- No CURVE (libsodium not ported)
- PUB/SUB over `qnx://` is guest-tested (transport suite
  case 5, ALL PASS since the 2026-12-12 subscription-encoding
  fix — see RESULTS.md §6 wave 3)
- Benchmarks **are measured** (RESULTS.md §6, raw logs in
  `logs/`; QEMU guest — all absolute values include QEMU
  TCG emulation overhead, so only the transport-to-transport
  comparison under identical conditions is meaningful).
  Wave-3 session (same-session figures): throughput
  12,145 msg/s at 64 B — still behind TCP loopback
  (26,493 msg/s) — and 9,959 msg/s at 1 KiB, ahead of TCP
  (4,404 msg/s); latency at 64 B is slightly behind TCP
  (2,719 µs vs 2,592 µs average round trip). The wave-3
  scatter/gather batch send was **neutral** — no measured
  improvement or regression; it is kept because it removes
  a marshalling copy and an allocation, not because it is
  faster. The `ZMQ_QNX_PRIORITY` option showed **no
  protective effect** in the priority-under-load demo
  (wave 3 measured it worse than no priority under load).
- Validation is QEMU x86_64 guest only

## Checklist

- [x] Port builds for x86_64 and aarch64le under SDP 8.0
- [x] Patch set regenerated from the working tree and
      verified against a pristine v4.3.5 checkout (all 21
      covered files byte-identical; see PATCHES.md inventory)

---

*Prepared 2026-12-11 for the QNX Global Hackathon
(Open-Source Contribution & Ports). Submitted 2026-12-12 as
https://github.com/qnx-ports/build-files/pull/377 (branch
`zeromq-port` in the ryosuke2011/build-files fork, adding
`ports/zeromq/` — README.md, Makefile, patches/).*
