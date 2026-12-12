# Devpost addendum — wave 5 (VERIFIED 2026-12-13, ready to paste)

Prepared 2026-12-13 for
https://devpost.com/software/zeromq-on-qnx-8-0-native-qnx-transport

**Status: verified. The guest re-run happened on
2026-12-13 and RESULTS.md §6 wave 5 records the measured
suite count: 89 PASS, 4 SKIP, 1 FAIL (log:
`logs/guest-tests-all-wave5-2026-12-13.log`). The text
below carries that measured count and is ready to paste.**

## Text to add

> **Update (Dec 13): the IPC unbind failure is fixed in
> libzmq.** Wave 4 root-caused `test_reconnect_ivl`'s IPC
> subtest failure (`zmq_unbind` → ENOENT) to a platform
> semantic difference: QNX's `getsockname()` returns the
> canonicalised absolute path of a UNIX socket (relative
> paths made absolute, symlinks resolved), while Linux
> returns the path exactly as bound — so the endpoint key
> stored at bind time never matched the literal string the
> test passed to `zmq_unbind`. Wave 5 adds the remedy on
> the libzmq side, following the existing TCP precedent in
> the same function: `term_endpoint` now canonicalises the
> IPC path (`realpath()`, with a working-directory
> fallback) when the literal lookup misses. The upstream
> suite in the QNX guest now reads **89 PASS, 4 SKIP,
> 1 FAIL**, with the only remaining
> failure being the UDP `sendto` to 0.0.0.0 case documented
> below, which is a QNX io-pkt stack behaviour with no
> library-side remedy. The patch is additive and inert on
> platforms whose `getsockname()` returns the bound path:
> the canonicalisation only runs after the literal lookup
> has already missed.

## Verification record

Verified 2026-12-13: rebuild exit 0, `guest/stage3`
restaged, full suite re-run in the QNX guest —
`test_reconnect_ivl` passes all three subtests (IPC
included), and the suite total is 89 PASS, 4 SKIP,
1 FAIL. See RESULTS.md §6 wave 5 and
`logs/guest-tests-all-wave5-2026-12-13.log`.
