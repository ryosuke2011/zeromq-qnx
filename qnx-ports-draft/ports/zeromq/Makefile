# DRAFT — qnx-ports/build-files port for ZeroMQ (libzmq 4.3.5)
#
# Prepared 2026-12-11 from the working port in qnx-zeromq/.
# NOT submitted. Before opening the PR, reconcile this layout
# with the current build-files repo conventions (common.mk
# include path, port directory naming, install staging) and
# regenerate the patch set from the working tree (see
# ../../PATCHES.md).
#
# Mirrors the recursive-Makefile style used by other ports in
# qnx-ports/build-files (cf. the BearSSL port, PR #371).

include ../../common.mk

PORT_NAME        = zeromq
PORT_VERSION     = 4.3.5
PORT_URL         = https://github.com/zeromq/libzmq/releases/download/v$(PORT_VERSION)/zeromq-$(PORT_VERSION).tar.gz
PORT_LICENSE     = MPL-2.0

# libzmq ships an upstream QNX build-system wrapper in build_qnx/;
# this port drives the standalone CMake build that was verified
# against SDP 8.0 (see zeromq.mk), because the upstream wrapper
# predates SDP 8.0 practice.
CMAKE_TOOLCHAIN  = $(PORT_DIR)/build_qnx/qnx.nto.toolchain.cmake

# Options verified on QNX 8.0.0 (SDP 8.0):
#   WITH_LIBSODIUM=OFF  libsodium is not ported yet (no CURVE)
#   ENABLE_WS=OFF       WebSocket transport builds but is not
#                       guest-tested
#   ENABLE_DRAFTS=OFF   release configuration
CMAKE_ARGS = -DCMAKE_TOOLCHAIN_FILE=$(CMAKE_TOOLCHAIN) \
             -DCMAKE_SYSTEM_PROCESSOR=$(CPU) \
             -DCMAKE_BUILD_TYPE=Release \
             -DWITH_LIBSODIUM=OFF \
             -DENABLE_WS=OFF \
             -DENABLE_DRAFTS=OFF

# aarch64le only: upstream's toolchain derives nto$(CPU)-ar =
# ntoaarch64le-ar, but SDP 8.0 ships ntoaarch64-ar.
ifeq ($(CPU),aarch64le)
CMAKE_ARGS += -DCMAKE_AR=ntoaarch64-ar -DCMAKE_RANLIB=ntoaarch64-ranlib
endif

all: build

build: clone patch
	cd $(PORT_DIR)/build-$(CPU) && \
	cmake .. $(CMAKE_ARGS) && $(MAKE) -j

install: build
	cd $(PORT_DIR)/build-$(CPU) && $(MAKE) install DESTDIR=$(INSTALL_ROOT)

clean:
	rm -rf $(PORT_DIR)/build-$(CPU)
