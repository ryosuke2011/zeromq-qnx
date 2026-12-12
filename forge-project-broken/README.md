# forge-project - upstream libzmq tests under QNX Forge

A QNX Forge project wrapper around a **third-party** test suite:
12 of the upstream libzmq 4.3.5 test programs (inproc / tcp / ipc
transports plus core behaviour tests), staged from
`../guest/stage` - the binaries built with the QNX SDP 8.0
toolchain and previously run in the guest by the suite's own
runner (27/27 passed, `../logs/guest-tests-2026-12-11.log`).

Purpose: prove Forge verifies projects it did not grow up with.
Run from the qnx-forge directory:

    python3 qnxforge.py --project ../qnx-zeromq/forge-project --name zmq-forge

`../forge-project-broken` is the negative-control twin: identical
except its guest-test.sh also runs a deliberately corrupted copy
of test_stream (ELF header overwritten). Forge must FAIL it.
