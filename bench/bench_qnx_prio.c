//  bench_qnx_prio.c - priority-under-load demo for the qnx:// transport.
//
//  Measures PAIR round-trip latency over qnx:// while (externally
//  started) CPU hogs saturate the guest, with and without
//  ZMQ_QNX_PRIORITY set on the sockets. The option pins the
//  transport's reader thread above the hogs' scheduling priority.
//
//  Usage:
//    bench_qnx_prio resp <endpoint> <count> <prio|-1>   (echo server)
//    bench_qnx_prio req  <endpoint> <count> <prio|-1>   (measures)
//
//  req prints one line: min/avg/p50/p99/max round-trip latency [us].

#include <zmq.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static long long now_us (void)
{
    struct timespec ts;
    clock_gettime (CLOCK_MONOTONIC, &ts);
    return (long long) ts.tv_sec * 1000000LL + ts.tv_nsec / 1000;
}

static int cmp_ll (const void *a_, const void *b_)
{
    const long long x = *(const long long *) a_;
    const long long y = *(const long long *) b_;
    return (x > y) - (x < y);
}

int main (int argc, char **argv)
{
    if (argc < 5) {
        fprintf (stderr, "usage: %s <resp|req> <endpoint> <count> <prio>\n",
                 argv[0]);
        return 2;
    }
    const char *role = argv[1];
    const char *endpoint = argv[2];
    const int count = atoi (argv[3]);
    const int prio = atoi (argv[4]);

    void *ctx = zmq_ctx_new ();
    void *s = zmq_socket (ctx, ZMQ_PAIR);
    if (prio > 0) {
        if (zmq_setsockopt (s, ZMQ_QNX_PRIORITY, &prio, sizeof (prio)) != 0) {
            fprintf (stderr, "setsockopt ZMQ_QNX_PRIORITY: %s\n",
                     zmq_strerror (errno));
            return 1;
        }
    }

    char buf[64];
    memset (buf, 'x', sizeof (buf));

    if (strcmp (role, "resp") == 0) {
        if (zmq_bind (s, endpoint) != 0) {
            fprintf (stderr, "bind %s: %s\n", endpoint,
                     zmq_strerror (errno));
            return 1;
        }
        printf ("resp ready %s prio=%d\n", endpoint, prio);
        fflush (stdout);
        for (int i = 0; i < count; i++) {
            if (zmq_recv (s, buf, sizeof (buf), 0) < 0) {
                fprintf (stderr, "resp recv: %s\n", zmq_strerror (errno));
                return 1;
            }
            if (zmq_send (s, buf, sizeof (buf), 0) < 0) {
                fprintf (stderr, "resp send: %s\n", zmq_strerror (errno));
                return 1;
            }
        }
        sleep (1); // let the last reply drain before exiting
    } else if (strcmp (role, "req") == 0) {
        if (zmq_connect (s, endpoint) != 0) {
            fprintf (stderr, "connect %s: %s\n", endpoint,
                     zmq_strerror (errno));
            return 1;
        }
        long long *lat =
          (long long *) malloc (sizeof (long long) * (size_t) count);
        long long sum = 0;
        for (int i = 0; i < count; i++) {
            const long long t0 = now_us ();
            if (zmq_send (s, buf, sizeof (buf), 0) < 0) {
                fprintf (stderr, "req send: %s\n", zmq_strerror (errno));
                return 1;
            }
            if (zmq_recv (s, buf, sizeof (buf), 0) < 0) {
                fprintf (stderr, "req recv: %s\n", zmq_strerror (errno));
                return 1;
            }
            const long long dt = now_us () - t0;
            lat[i] = dt;
            sum += dt;
        }
        qsort (lat, (size_t) count, sizeof (long long), cmp_ll);
        printf ("prio-demo count=%d prio=%d min=%lld avg=%lld p50=%lld "
                "p99=%lld max=%lld [us]\n",
                count, prio, lat[0], sum / count, lat[count / 2],
                lat[(count * 99) / 100], lat[count - 1]);
        fflush (stdout);
        free (lat);
    } else {
        fprintf (stderr, "unknown role %s\n", role);
        return 2;
    }

    zmq_close (s);
    zmq_ctx_term (ctx);
    return 0;
}
