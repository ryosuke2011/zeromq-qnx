# QNX Forge project wrapper for the UPSTREAM libzmq test suite.
# This is a third-party project (ZeroMQ / libzmq 4.3.5), not one of
# the Forge author's own projects: the "build" stage stages a fixed
# subset of the upstream test binaries plus the shared library,
# exactly as built with the QNX SDP toolchain and previously staged
# for the guest test run recorded in ../logs/guest-tests-2026-12-11.log
# (27/27 passed). Forge then verifies them end-to-end in the guest.
STAGE := ../guest/stage
TESTS := test_pair_inproc test_reqrep_inproc test_inproc_connect \
         test_pair_tcp test_reqrep_tcp test_stream \
         test_pair_ipc test_reqrep_ipc \
         test_hwm test_ctx_options test_term_endpoint test_proxy
ARTIFACTS := $(TESTS) libzmq.so.5.2.5 libzmq.so.5
all: stage
stage:
	rm -rf build
	mkdir -p build
	cp $(addprefix $(STAGE)/,$(ARTIFACTS)) build/
	chmod +x $(addprefix build/,$(TESTS))
clean:
	rm -rf build
