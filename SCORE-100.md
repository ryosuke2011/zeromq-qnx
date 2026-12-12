# ZeroMQ (qnx://) — SCORE-100 Checklist
- Category: Open-Source Contribution & Ports
- Audit v2: **73 = Tech 22 / Design 10 / Impact 20 / Innovation 21** (was 53; "85 if completed" estimate was **withdrawn** by audit after measurement)
- Rule: numbers only from README.md / RESULTS.md / logs/ / forge-project/forge-report/report.json.

## 1. Technological Implementation (25) — audit 22
### Evidence needed
- Native transport source, guest test logs per pattern, upstream suite at scale, benchmarks vs tcp/inproc in same session with raw logs, cross-arch build log.
### Present
- Transport source in `src/libzmq/src/`: qnx_transport / qnx_address / qnx_engine / qnx_listener / qnx_connecter (10 files, audit-confirmed).
- RESULTS.md §5 + `logs/test_qnx_transport-2026-12-11.log` and wave2 log: ALL PASS — PAIR + 3-part multipart + priority option, REQ/REP, ROUTER/DEALER, peer `kill -9` → disconnect event.
- RESULTS.md §3 + `logs/guest-tests-2026-12-11.log`: upstream subset **27/27 PASS** (inproc 4, tcp 6, ipc 4, common 13).
- RESULTS.md §6 wave 2 + `logs/benchmark-d5-wave2-2026-12-11.log`: throughput 64B **13,161 msg/s**, 1KiB **11,500 msg/s**; latency 64B 2,384.564 µs vs tcp 2,573.134 µs.
- aarch64le cross-build success: `logs/build-aarch64le.log` (execution not performed — free SDP constraint, RESULTS.md §4).
- Forge third-party-style verification: `forge-project/forge-report/report.json` — libzmq 12/12 PASS (see qnx-forge RESULTS.md).
### Missing / deductions
- Upstream evidence is only a 27-test subset vs king's 1,580 — order-of-magnitude gap (audit).
- **64B throughput still trails tcp loopback: 13,161 vs 33,592 msg/s (39% in audit wording)** — core message size loses; 1KiB win (11,500 vs 5,105) does not erase this.
- PUB/SUB over qnx:// not guest-tested; WebSocket builds but not guest-tested; CURVE/libsodium not ported (RESULTS.md §7).
- D6 one-command `build-qnx.sh` not yet written (README.md status table).

## 2. Design (25) — audit 10 (lowest in portfolio)
### Evidence needed
- A live Devpost page at all, plus gallery, video, architecture, and a judge-touchable dashboard.
### Present
- DESIGN.md, README.md, RESULTS.md, PROGRESS.md are complete as repo documents; NEW `dashboard/index.html` (sortable wave-2 table, benchmark/transport/guest log tabs).
### Missing / deductions (audit, structural)
- **Devpost page does not exist at all** — judge-facing surface is zero despite draft/video reportedly prepared in submission-prep. Audit: +2 was only for package completeness.
- D8 CODELAB.md **not yet written** (README.md + RESULTS.md §7).
- STATUS.md in submission-prep still carries wave-1 numbers (2,780 msg/s) — must be updated to wave-2 13,161 before submission or wrong numbers will be submitted (audit warning).
- [ ] Create Devpost page, [ ] write CODELAB.md, [ ] link dashboard, [ ] fix STATUS.md numbers.

## 3. Potential Impact (25) — audit 20
### Evidence needed
- Submitted qnx-ports PR, downstream adopter, man-page/API doc for the new transport and option.
### Present
- `qnx-ports-draft/` with PATCHES.md, PR.md, 3 patches, pristine-apply verification (per audit); libzmq is foundational infrastructure.
- `ZMQ_QNX_PRIORITY` implemented (option id 125, range −1..255, RESULTS.md §5).
### Missing
- **PR is draft only, not submitted** (README.md D7).
- Man-page-style doc for `ZMQ_QNX_PRIORITY` not yet written (README.md D3 note).
- No external adopter evidence.

## 4. Innovation & AI Creativity (25) — audit 21
### Evidence needed
- Prove native IPC semantics TCP cannot give: kernel disconnect pulse, priority inheritance with a measured effect.
### Present
- New first-class `qnx://` transport on MsgSend/MsgReceive/pulses/name namespace — genuine new code (audit).
- Disconnect detection via pulse, demonstrated by kill -9 test case 4.
- Honest negative result kept in RESULTS.md §6: priority demo wave1 avg 71,412 µs (priority=30) vs 72,062 µs (none); wave2 hogs+priority 70,595 vs hogs 77,516 — audit: option alone does not protect starved application threads.
### Missing / deductions
- **Headline priority-inheritance claim has no standalone measured effect** — disclosed, but earns no points until paired with application-thread priority and re-measured.
- [ ] Re-run priority demo with application threads prioritised; publish before/after or drop the headline.

## Brush-up wave 2026-12-12 — status
- **RESOLVED**: PUB/SUB over qnx:// — was untested; the new case 5 found it completely broken (subscriptions flattened to bare topics) and the ZMTP wire-form fix makes the suite ALL PASS (5 cases).
- **RESOLVED (evidence width)**: upstream suite 27 -> 94 binaries run in guest: 88 PASS / 4 SKIP / 2 environmental FAIL (documented in RESULTS.md §6 wave 3).
- **MEASURED, NEUTRAL**: wave-3 scatter/gather batch send — same-session ratios unchanged within drift (64B 0.46x tcp, 1KiB 2.26x tcp); kept for the removed copy, not claimed as faster. 64B throughput still trails TCP — structural (rendezvous), unchanged.
- **REGENERATED**: qnx-ports patches for the wave-3 tree, re-verified byte-identical vs pristine v4.3.5 (PATCHES.md).
- **REMAINING**: Devpost page still does not exist (submission step, outside this wave); CODELAB.md (D8) and build-qnx.sh (D6) still not written; PR still draft; priority headline still has no protective measured effect (wave 3: hogs+prio30 avg 126,693 us vs hogs 79,187 us — reported as measured).
