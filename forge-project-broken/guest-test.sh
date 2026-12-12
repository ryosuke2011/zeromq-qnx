#!/bin/sh
# Forge guest test (NEGATIVE CONTROL variant of ../forge-project):
# the same upstream libzmq subset, plus one deliberately corrupted
# artifact. test_stream_broken is a copy of test_stream with its
# ELF header overwritten - a stand-in for a corrupted deployment.
# Forge must report this project FAIL; a PASS here would mean the
# pipeline cannot fail and is therefore worthless.
cd /data/zmq-forge-broken || exit 1
export LD_LIBRARY_PATH=/data/zmq-forge-broken
TESTS="test_pair_inproc test_reqrep_inproc test_inproc_connect test_pair_tcp test_reqrep_tcp test_stream test_pair_ipc test_reqrep_ipc test_hwm test_ctx_options test_term_endpoint test_proxy"
run_one() {  # $1 = binary, $2 = result name
  ./$1 > out.$2.log 2>&1 &
  pid=$!
  n=0
  while kill -0 $pid 2>/dev/null && [ $n -lt 15 ]; do sleep 1; n=$((n+1)); done
  if kill -0 $pid 2>/dev/null; then
    kill -9 $pid 2>/dev/null
    echo "FORGE-RESULT: FAIL $2 timeout"
  else
    wait $pid
    if [ $? -eq 0 ]; then echo "FORGE-RESULT: PASS $2"; else echo "FORGE-RESULT: FAIL $2 rc=$?"; fi
  fi
}
for t in $TESTS; do
  if [ ! -x ./$t ]; then echo "FORGE-RESULT: FAIL $t missing"; continue; fi
  run_one $t $t
done
cp test_stream test_stream_broken
printf 'XXXX' | dd of=test_stream_broken bs=1 seek=0 conv=notrunc 2>/dev/null
chmod +x test_stream_broken
run_one test_stream_broken test_stream_broken
exit 0
