// libzmq-level two-process probe for qnx:// with socket monitors.
// Usage: probe_zmq server <endpoint> | client <endpoint>
#include <zmq.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void drain_events (void *mon, const char *who)
{
    while (1) {
        zmq_msg_t msg;
        zmq_msg_init (&msg);
        if (zmq_msg_recv (&msg, mon, ZMQ_DONTWAIT) < 0) {
            zmq_msg_close (&msg);
            return;
        }
        if (zmq_msg_size (&msg) >= sizeof (uint16_t) + sizeof (int32_t)) {
            const char *d = (const char *) zmq_msg_data (&msg);
            uint16_t ev;
            int32_t val;
            memcpy (&ev, d, sizeof (ev));
            memcpy (&val, d + sizeof (ev), sizeof (val));
            fprintf (stderr, "[%s] event=%u value=%d\n", who, ev, val);
        }
        zmq_msg_close (&msg);
        // second frame: endpoint string
        int more = 0;
        size_t msz = sizeof (more);
        zmq_getsockopt (mon, ZMQ_RCVMORE, &more, &msz);
        if (more) {
            zmq_msg_t m2;
            zmq_msg_init (&m2);
            zmq_msg_recv (&m2, mon, 0);
            zmq_msg_close (&m2);
        }
    }
}

static void *monitor_connect (void *ctx, const char *addr)
{
    void *mon = zmq_socket (ctx, ZMQ_PAIR);
    if (zmq_connect (mon, addr) != 0) {
        fprintf (stderr, "monitor connect failed: %s\n", zmq_strerror (errno));
    }
    return mon;
}

int main (int argc, char **argv)
{
    if (argc < 3)
        return 2;
    const char *mode = argv[1];
    const char *endpoint = argv[2];

    void *ctx = zmq_ctx_new ();
    void *s = zmq_socket (ctx, ZMQ_PAIR);

    if (strcmp (mode, "server") == 0) {
        zmq_socket_monitor (s, "inproc://mon-srv", ZMQ_EVENT_ALL);
        void *mon = monitor_connect (ctx, "inproc://mon-srv");
        if (zmq_bind (s, endpoint) != 0) {
            fprintf (stderr, "SERVER bind failed: %s\n",
                     zmq_strerror (errno));
            return 1;
        }
        fprintf (stderr, "SERVER bound %s\n", endpoint);
        fprintf (stderr, "SERVER sending world (blocking)\n");
        int src = zmq_send (s, "world", 5, 0);
        fprintf (stderr, "SERVER send world rc=%d\n", src);
        for (int i = 0; i < 30; ++i) {
            drain_events (mon, "SERVER");
            zmq_pollitem_t it;
            it.socket = s;
            it.fd = 0;
            it.events = ZMQ_POLLIN;
            it.revents = 0;
            if (zmq_poll (&it, 1, 500) > 0) {
                char buf[128];
                int n = zmq_recv (s, buf, sizeof (buf) - 1, 0);
                if (n >= 0) {
                    buf[n] = '\0';
                    fprintf (stderr, "SERVER RECV '%s'\n", buf);
                    zmq_send (s, "world", 5, 0);
                    fprintf (stderr, "SERVER SENT world\n");
                }
            }
        }
        drain_events (mon, "SERVER");
        fprintf (stderr, "SERVER done\n");
        return 0;
    }

    if (strcmp (mode, "client") == 0) {
        zmq_socket_monitor (s, "inproc://mon-cli", ZMQ_EVENT_ALL);
        void *mon = monitor_connect (ctx, "inproc://mon-cli");
        if (zmq_connect (s, endpoint) != 0) {
            fprintf (stderr, "CLIENT connect failed: %s\n",
                     zmq_strerror (errno));
            return 1;
        }
        fprintf (stderr, "CLIENT connecting %s\n", endpoint);
        sleep (2);
        drain_events (mon, "CLIENT");
        fprintf (stderr, "CLIENT sending hello\n");
        int rc = zmq_send (s, "hello", 5, 0);
        fprintf (stderr, "CLIENT send rc=%d errno=%s\n", rc,
                 rc < 0 ? zmq_strerror (errno) : "ok");
        for (int i = 0; i < 20; ++i) {
            drain_events (mon, "CLIENT");
            zmq_pollitem_t it;
            it.socket = s;
            it.fd = 0;
            it.events = ZMQ_POLLIN;
            it.revents = 0;
            if (zmq_poll (&it, 1, 500) > 0) {
                char buf[128];
                int n = zmq_recv (s, buf, sizeof (buf) - 1, 0);
                if (n >= 0) {
                    buf[n] = '\0';
                    fprintf (stderr, "CLIENT RECV '%s'\n", buf);
                    break;
                }
            }
        }
        drain_events (mon, "CLIENT");
        fprintf (stderr, "CLIENT done\n");
        return 0;
    }
    return 2;
}
