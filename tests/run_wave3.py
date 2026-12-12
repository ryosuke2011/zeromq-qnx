#!/usr/bin/env python3
"""ZeroMQ brush-up wave guest session:
  1. deploy stage3 (rebuilt libzmq + all test/bench binaries)
  2. test_qnx_transport (now incl. case 5 PUB/SUB)
  3. D5 bench re-run (wave-3 scatter/gather batch send)
  4. expanded upstream suite (all staged test_* binaries)
Raw outputs are saved under logs/ with wave3 tags.
"""
import os, socket, subprocess, sys, time

PROJECT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STAGE3 = os.path.join(PROJECT, "guest", "stage3")
SERIAL_SOCK = "/tmp/qnx-serial.sock"
PORT = 8913

class Console:
    def __init__(self):
        self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.s.connect(SERIAL_SOCK)
        self.s.settimeout(2.0)
        self.buf = b""
    def read_until(self, needle, timeout):
        end = time.time() + timeout
        while needle.encode() not in self.buf:
            if time.time() > end:
                raise TimeoutError("waiting for %r; tail: %r" % (needle, self.buf[-300:]))
            try:
                data = self.s.recv(65536)
                if data:
                    self.buf += data
            except socket.timeout:
                pass
        idx = self.buf.index(needle.encode()) + len(needle)
        out, self.buf = self.buf[:idx], self.buf[idx:]
        return out.decode(errors="replace")
    def cmd(self, command, tag, timeout=120):
        self.buf = b""
        line = 'echo "PG-BEGIN-""%s"; %s; echo "PG-END-""%s" rc=$?\n' % (tag, command, tag)
        self.s.sendall(line.encode())
        text = self.read_until("PG-END-%s" % tag, timeout)
        try:
            text += self.read_until("\n", 5)
        except TimeoutError:
            pass
        return text

def deploy(con, files, gdir):
    con.cmd("mkdir -p %s" % gdir, "MK", timeout=30)
    for i in range(0, len(files), 6):
        chunk = files[i:i + 6]
        cmd = "cd %s && " % gdir + " && ".join(
            "curl -s -O http://10.0.2.2:%d/%s" % (PORT, f) for f in chunk)
        out = con.cmd(cmd, "DEP%d" % i, timeout=120)
        assert "rc=0" in out, out[-300:]
    con.cmd("cd %s && chmod +x test_* local_* remote_* inproc_* bench_qnx_prio hog 2>/dev/null; "
            "ln -sf libzmq.so.5.2.5 libzmq.so.5; ls | wc -l" % gdir, "CHMOD", timeout=60)

def body(text, tag):
    t = text.split("PG-BEGIN-%s" % tag, 1)[1].split("PG-END-%s" % tag, 1)[0]
    return t.replace("\r\n", "\n").replace("\r", "\n")

def main():
    which = sys.argv[1] if len(sys.argv) > 1 else "all"
    files = sorted(os.listdir(STAGE3))
    server = subprocess.Popen([sys.executable, "-m", "http.server", str(PORT),
                               "--bind", "0.0.0.0"], cwd=STAGE3,
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        time.sleep(1)
        con = Console()
        for attempt in range(40):
            con.s.sendall(b"\n")
            try:
                con.read_until("#", 8)
                break
            except TimeoutError:
                if attempt == 39:
                    raise
                print("console busy (attempt %d)" % attempt, flush=True)
        if which in ("all", "deploy"):
            deploy(con, files, "/data/zmqtests")
            print("deployed %d files to /data/zmqtests" % len(files), flush=True)
        if which in ("all", "transport"):
            out = con.cmd("cd /data/zmqtests && LD_LIBRARY_PATH=/data/zmqtests "
                          "./test_qnx_transport 2>&1; echo RC=$?", "TT", timeout=300)
            t = body(out, "TT")
            print(t[-1200:], flush=True)
            with open(os.path.join(PROJECT, "logs", "test_qnx_transport-wave3-2026-12-12.log"), "w") as f:
                f.write(t)
        if which in ("all", "bench"):
            con.cmd("mkdir -p /data/zmqbench && cd /data/zmqtests && "
                    "cp libzmq.so.5.2.5 local_lat remote_lat local_thr remote_thr "
                    "inproc_lat inproc_thr bench_qnx_prio hog run_bench.sh /data/zmqbench/", "BCP", timeout=60)
            out = con.cmd("cd /data/zmqbench && sh run_bench.sh; echo BENCHRC=$?; "
                          "tail -5 bench_results.txt", "BENCH", timeout=1800)
            t = body(out, "BENCH")
            print(t[-800:], flush=True)
            full = con.cmd("cat /data/zmqbench/bench_results.txt", "BCAT", timeout=120)
            with open(os.path.join(PROJECT, "logs", "benchmark-wave3-2026-12-12.log"), "w") as f:
                f.write(body(full, "BCAT"))
            print("bench log saved", flush=True)
        if which in ("all", "tests"):
            out = con.cmd("cd /data/zmqtests && sh run_tests_all.sh", "TESTS", timeout=3600)
            t = body(out, "TESTS")
            print(t[-1500:], flush=True)
            with open(os.path.join(PROJECT, "logs", "guest-tests-all-wave3-2026-12-12.log"), "w") as f:
                f.write(t)
        con.s.close()
    finally:
        server.terminate()

if __name__ == "__main__":
    main()
