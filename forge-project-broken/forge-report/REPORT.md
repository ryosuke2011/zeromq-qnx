# QNX Forge report - zmq-forge-broken
Verdict: **FAIL** (see stages)
Started: 2026-12-11T20:46:15+0000

## build: OK
- build/libzmq.so.5 (1164144 B) sha256 `a294219050a2234e...`
- build/libzmq.so.5.2.5 (1164144 B) sha256 `a294219050a2234e...`
- build/test_ctx_options (54592 B) sha256 `9e49dbdfb0034e44...`
- build/test_hwm (54960 B) sha256 `2ccfae15236b4001...`
- build/test_inproc_connect (58976 B) sha256 `c424903fa0a91193...`
- build/test_pair_inproc (50056 B) sha256 `bc4e9a7cba5fbe60...`
- build/test_pair_ipc (58592 B) sha256 `9dec90046a7c5d83...`
- build/test_pair_tcp (50024 B) sha256 `aed2fab43255478b...`
- build/test_proxy (62760 B) sha256 `d218d3b5591066ab...`
- build/test_reqrep_inproc (49920 B) sha256 `924756c28d54a34b...`
- build/test_reqrep_ipc (58192 B) sha256 `868a878d81180bfe...`
- build/test_reqrep_tcp (54592 B) sha256 `74097a19b65b2c0a...`
- build/test_stream (58440 B) sha256 `6d9c5159e9834905...`
- build/test_term_endpoint (54360 B) sha256 `db6720d1f28847cc...`

## boot: OK

## deploy: OK

## test: FAILED
- PASS: test_pair_inproc
- PASS: test_reqrep_inproc
- PASS: test_inproc_connect
- PASS: test_pair_tcp
- PASS: test_reqrep_tcp
- PASS: test_stream
- PASS: test_pair_ipc
- PASS: test_reqrep_ipc
- PASS: test_hwm
- PASS: test_ctx_options
- PASS: test_term_endpoint
- PASS: test_proxy
- FAIL: test_stream_broken
