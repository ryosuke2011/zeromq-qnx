# Patch set — ZeroMQ QNX port (GENERATED; PR #377 carries the wave-3 set)

**Status: the wave-3 set was generated, verified, and
submitted 2026-12-12 as
https://github.com/qnx-ports/build-files/pull/377
(`ports/zeromq/patches/` in that PR). The set in this
directory was regenerated on 2026-12-12 for wave 4
(BATCH reply-before-enqueue in `qnx_engine.cpp`) and again
on 2026-12-13 for wave 5 (IPC unbind canonicalisation in
`src/socket_base.cpp` / `src/socket_base.hpp`), and
re-verified the same way each time; PR #377 has not been
updated and still carries the wave-3 set.** The three
patches below were produced from the working tree
(`src/libzmq`) diff against the pristine libzmq
**v4.3.5** tag, and verified by applying them in order
to a fresh v4.3.5 checkout: all 22 covered files
reproduce the working tree byte-for-byte. They live in
`qnx-ports-draft/patches/`.

| Patch | Files | Lines | Content |
|---|---|---|---|
| `0001-qnx-transport-sources.patch` | 10 new | +1,899 | The `qnx://` transport itself (section A) |
| `0002-qnx-transport-integration.patch` | 8 modified | +144 / −4 | libzmq integration points (section B) |
| `0003-qnx-build-and-tests.patch` | 4 (3 modified + 1 new) | +368 | CMake wiring, platform define, guest test (section C) |

Total: 22 files, +2,411 / −4. The only removed lines are
in `src/socket_base.cpp`, where wave 5 rewrites the
`term_endpoint` protocol dispatch (a 4-line ternary
becomes an if/else that can also call the IPC
canonicalisation); everything else is additive.

## A. New files — the `qnx://` transport (patch 0001)

All under `src/libzmq/src/`:

| File | Content |
|---|---|
| `qnx_transport.hpp` / `qnx_transport.cpp` | Wire format (12-byte header `{type, flags, length}`) + handshake structs (HELLO/READY) |
| `qnx_address.hpp` / `qnx_address.cpp` | Endpoint parse/validate for `qnx://<name>` |
| `qnx_engine.hpp` / `qnx_engine.cpp` | `i_engine` implementation: reader thread (`MsgReceive`), bounded handoff queue, signaler poke, `MsgSendv` output with wave-2 frame batching (wave-3: scatter/gather, no marshalling copy; wave-4: BATCH receive validates, replies, then enqueues), subscription frames re-encoded in ZMTP wire form (0x01/0x00 + topic) so PUB/SUB works, disconnect-pulse teardown |
| `qnx_listener.hpp` / `qnx_listener.cpp` | `name_attach` endpoint, accept loop, per-connection channel creation, engine factory |
| `qnx_connecter.hpp` / `qnx_connecter.cpp` | `name_open`, reconnect backoff against the standard ZMQ reconnect options, engine factory |

## B. Modified upstream files — integration (patch 0002)

| File | Change |
|---|---|
| `src/address.hpp` / `src/address.cpp` | `protocol_name::qnx`, `qnx_address_t` in the resolved-address union |
| `src/socket_base.cpp` | bind/connect dispatch for the `qnx` protocol (mirrors the tipc/vmci blocks); wave 5: `resolve_ipc_addr` — `term_endpoint` canonicalises the IPC path (`realpath()`, cwd fallback) when the literal lookup misses, fixing `zmq_unbind` ENOENT on QNX, whose `getsockname()` returns the canonicalised absolute path |
| `src/socket_base.hpp` | declaration of `resolve_ipc_addr` (wave 5, `ZMQ_HAVE_IPC` guard) |
| `src/session_base.cpp` | `start_connecting` wiring for the qnx connecter |
| `src/options.hpp` / `src/options.cpp`, `include/zmq.h` | `ZMQ_QNX_PRIORITY` option (id 125, range −1..255, reader-thread priority) get/set plumbing |

## C. Build wiring and test (patch 0003)

| File | Change |
|---|---|
| `CMakeLists.txt` (top level) | `ZMQ_HAVE_QNX_TRANSPORT` set when `CMAKE_SYSTEM_NAME` is QNX; transport sources appended to `cxx-sources` under that gate |
| `builds/cmake/platform.hpp.in` | `#cmakedefine ZMQ_HAVE_QNX_TRANSPORT` |
| `tests/CMakeLists.txt` | `test_qnx_transport` registered (QNX only) |
| `tests/test_qnx_transport.cpp` (new) | Guest transport suite: PAIR + multipart, REQ/REP, ROUTER/DEALER, peer-death detection, PUB/SUB topic filtering (case 5, added 2026-12-12) |

## D. Build-only findings (no source change)

- The library itself builds with **zero source changes** using
  upstream's `build_qnx/qnx.nto.toolchain.cmake` under SDP 8.0.
- aarch64le: the toolchain derives `ntoaarch64le-ar`, which
  SDP 8.0 does not ship (it ships `ntoaarch64-ar`); the port's
  Makefile overrides `CMAKE_AR` / `CMAKE_RANLIB` instead of
  patching the toolchain file.

## E. Deliberately not in the patch set

- libsodium / CURVE (not ported)
- WebSocket transport validation (builds, not guest-tested)
- Benchmark harness programs (`bench_qnx_prio`, `hog`) — these
  are project-side measurement tools, not part of the port
