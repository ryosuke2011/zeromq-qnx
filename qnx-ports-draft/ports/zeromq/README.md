# ZeroMQ (libzmq) port for QNX 8.0 — DRAFT

**Status: draft, not submitted.** Prepared 2026-12-11 from the
working port; see `../../PR.md` for the draft pull-request text
and `../../PATCHES.md` for the change-set inventory.

## What this port adds

1. A maintained CMake build of **libzmq 4.3.5** for QNX 8.0
   (x86_64 and aarch64le) under SDP 8.0. Upstream ships only a
   4.3.4-era build-system wrapper (`build_qnx/`) and one
   `ZMQ_HAVE_QNXNTO` ifdef.
2. A new first-class transport, **`qnx://`**, implemented on
   QNX native message passing (channels, `MsgSend`/`MsgReceive`,
   `_NTO_CHF_DISCONNECT` pulses, `name_attach` endpoints), plus
   the `ZMQ_QNX_PRIORITY` socket option (id 125).

## Verified (QNX 8.0.0, QEMU x86_64 guest)

- Upstream test subset in guest: **27/27 PASS** (inproc, tcp,
  ipc, common)
- `qnx://` transport suite: **ALL PASS** — PAIR + multipart,
  REQ/REP, ROUTER/DEALER routing id, peer `kill -9` →
  `ZMQ_EVENT_DISCONNECTED`
- aarch64le: cross-build succeeds; **execution not verified**
  (the free SDP cannot build an aarch64 guest image)

Full measured results and raw logs live in the project repo
(RESULTS.md / logs/).

## Build

```sh
source <SDP>/qnxsdp-env.sh
make CPU=x86_64        # or CPU=aarch64le
make CPU=x86_64 install
```

## Known limitations

- No CURVE support: libsodium is not ported
  (`WITH_LIBSODIUM=OFF`).
- WebSocket transport builds but is not guest-tested
  (`ENABLE_WS=OFF` in this port's default configuration).
- PUB/SUB over `qnx://` is not guest-tested yet.
- Benchmarks of `qnx://` vs tcp/inproc are not yet measured;
  no performance figures are claimed.
