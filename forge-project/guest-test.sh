#!/bin/sh
# Forge guest test: upstream libzmq test subset on QNX 8.0.
# Each test runs under a 15 s watchdog (same pattern as the suite's
# own guest runner); PASS/FAIL is the test's own exit code.
cd /data/zmq-forge || exit 1
export LD_LIBRARY_PATH=/data/zmq-forge
TESTS="test_pair_inproc test_reqrep_inproc test_inproc_connect test_pair_tcp test_reqrep_tcp test_stream test_pair_ipc test_reqrep_ipc test_hwm test_ctx_options test_term_endpoint test_proxy"
for t in $TESTS; do
  if [ ! -x ./$t ]; then echo "FORGE-RESULT: FAIL $t missing"; continue; fi
  ./$t > out.$t.log 2>&1 &
  pid=$!
  n=0
  while kill -0 $pid 2>/dev/null && [ $n -lt 15 ]; do sleep 1; n=$((n+1)); done
  if kill -0 $pid 2>/dev/null; then
    kill -9 $pid 2>/dev/null
    echo "FORGE-RESULT: FAIL $t timeout"
  else
    wait $pid
    if [ $? -eq 0 ]; then echo "FORGE-RESULT: PASS $t"; else echo "FORGE-RESULT: FAIL $t rc=$?"; fi
  fi
done
exit 0
