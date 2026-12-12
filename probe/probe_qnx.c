/* Primitives probe for the qnx:// transport design.
 * Plain QNX C, no libzmq. Exercises, outside the library:
 *   - name_attach / name_open HELLO -> READY handshake with a
 *     per-connection data channel created by the server
 *   - MsgSendv DATA frame with the engine's exact iov pattern
 *     (2 send parts, 1 zero-length reply part)
 *   - _PULSE_CODE_DISCONNECT delivery when the client is killed
 *   - whether ChannelDestroy unblocks a MsgReceive, and its return
 *     code while a peer coid is attached
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/neutrino.h>
#include <sys/dispatch.h>

struct hdr {
    unsigned type;
    unsigned flags;
    unsigned length;
};
struct hello {
    struct hdr h;
    unsigned version;
    unsigned socket_type;
    int reply_pid;
    int reply_chid;
    unsigned rid_size;
    char rid[256];
};
struct ready {
    struct hdr h;
    unsigned version;
    unsigned socket_type;
    int pid;
    int chid;
    unsigned rid_size;
    char rid[256];
};

#define MSG_HELLO 1
#define MSG_READY 2
#define MSG_DATA 3

static int run_server (const char *name)
{
    name_attach_t *att = name_attach (NULL, name, 0);
    if (!att) {
        perror ("name_attach");
        return 1;
    }
    printf ("SERVER attached chid=%d\n", att->chid);
    fflush (stdout);

    union {
        char raw[64];
        struct _pulse pulse;
        struct hdr h;
    } u;
    struct _msg_info info;
    int rcvid = MsgReceive (att->chid, u.raw, sizeof (u.raw), &info);
    if (rcvid <= 0) {
        printf ("SERVER hello receive rcvid=%d errno=%d\n", rcvid, errno);
        return 1;
    }
    struct hello hello;
    memcpy (&hello, u.raw, sizeof (u.raw) < sizeof (hello) ? sizeof (u.raw)
                                                           : sizeof (hello));
    if (info.srcmsglen > (int) sizeof (u.raw)) {
        int n = MsgRead (rcvid, (char *) &hello + sizeof (u.raw),
                         sizeof (hello) - sizeof (u.raw), sizeof (u.raw));
        printf ("SERVER MsgRead rest=%d (want %d)\n", n,
                (int) (sizeof (hello) - sizeof (u.raw)));
    }
    printf ("SERVER HELLO type=%u len=%u srcmsglen=%d reply_pid=%d "
            "reply_chid=%d\n",
            hello.h.type, hello.h.length, info.srcmsglen, hello.reply_pid,
            hello.reply_chid);
    fflush (stdout);

    int data_chid = ChannelCreate (_NTO_CHF_DISCONNECT);
    int back_coid = ConnectAttach (0, hello.reply_pid, hello.reply_chid, 0, 0);
    printf ("SERVER data_chid=%d back_coid=%d errno=%d\n", data_chid,
            back_coid, errno);
    struct ready ready;
    memset (&ready, 0, sizeof (ready));
    ready.h.type = MSG_READY;
    ready.h.length = sizeof (ready) - sizeof (ready.h);
    ready.version = 1;
    ready.socket_type = 99;
    ready.pid = getpid ();
    ready.chid = data_chid;
    int rc = MsgReply (rcvid, 0, &ready, sizeof (ready));
    printf ("SERVER MsgReply rc=%d errno=%d\n", rc, errno);
    fflush (stdout);

    /* data plane: receive on the dedicated channel */
    for (;;) {
        union {
            char raw[64];
            struct _pulse pulse;
            struct hdr h;
        } d;
        struct _msg_info di;
        int r = MsgReceive (data_chid, d.raw, sizeof (d.raw), &di);
        if (r == -1) {
            printf ("SERVER data MsgReceive -1 errno=%d\n", errno);
            return 1;
        }
        if (r == 0) {
            printf ("SERVER PULSE code=%d scoid=%d\n", (int) d.pulse.code,
                    (int) d.pulse.scoid);
            if (d.pulse.code == _PULSE_CODE_DISCONNECT) {
                printf ("SERVER DISCONNECT DETECTED\n");
                return 0;
            }
            continue;
        }
        char payload[128];
        int plen = d.h.length;
        memcpy (payload, d.raw + sizeof (struct hdr),
                plen < 40 ? plen : 40);
        payload[plen < 40 ? plen : 40] = '\0';
        printf ("SERVER DATA type=%u flags=%u len=%d payload='%s'\n",
                d.h.type, d.h.flags, plen, payload);
        fflush (stdout);
        MsgReply (r, 0, NULL, 0);
    }
}

static int run_client (const char *name, int die)
{
    int chid = ChannelCreate (_NTO_CHF_DISCONNECT);
    printf ("CLIENT chid=%d\n", chid);
    int coid = name_open (name, 0);
    printf ("CLIENT name_open coid=%d errno=%d\n", coid, errno);
    if (coid == -1)
        return 1;

    struct hello hello;
    memset (&hello, 0, sizeof (hello));
    hello.h.type = MSG_HELLO;
    hello.h.length = sizeof (hello) - sizeof (hello.h);
    hello.version = 1;
    hello.socket_type = 99;
    hello.reply_pid = getpid ();
    hello.reply_chid = chid;
    struct ready ready;
    memset (&ready, 0, sizeof (ready));
    int rc = MsgSend (coid, &hello, sizeof (hello), &ready, sizeof (ready));
    printf ("CLIENT HELLO MsgSend rc=%d errno=%d ready.type=%u ready.pid=%d "
            "ready.chid=%d\n",
            rc, errno, ready.h.type, ready.pid, ready.chid);
    name_close (coid);
    if (rc == -1)
        return 1;

    int dcoid = ConnectAttach (0, ready.pid, ready.chid, 0, 0);
    printf ("CLIENT data coid=%d errno=%d\n", dcoid, errno);

    struct hdr h;
    h.type = MSG_DATA;
    h.flags = 0;
    h.length = 5;
    const char *body = "hello";
    iov_t siov[2];
    SETIOV (&siov[0], &h, sizeof (h));
    SETIOV (&siov[1], body, 5);
    iov_t riov;
    char sink;
    SETIOV (&riov, &sink, 0);
    rc = MsgSendv (dcoid, siov, 2, &riov, 1);
    printf ("CLIENT MsgSendv DATA rc=%d errno=%d\n", rc, errno);
    fflush (stdout);

    if (die) {
        printf ("CLIENT waiting to be killed\n");
        fflush (stdout);
        for (;;)
            pause ();
    }
    return 0;
}

static void *blocked_receiver (void *arg)
{
    int chid = (int) (long) arg;
    char buf[16];
    int r = MsgReceive (chid, buf, sizeof (buf), NULL);
    printf ("DESTROY-TEST receiver woke: rcvid=%d errno=%d\n", r, errno);
    fflush (stdout);
    return NULL;
}

static int run_destroy_test (void)
{
    int chid = ChannelCreate (_NTO_CHF_DISCONNECT);
    /* a peer coid attached to the channel (from our own process) */
    int coid = ConnectAttach (0, getpid (), chid, 0, 0);
    pthread_t th;
    pthread_create (&th, NULL, blocked_receiver, (void *) (long) chid);
    sleep (1);
    errno = 0;
    int rc = ChannelDestroy (chid);
    printf ("DESTROY-TEST ChannelDestroy rc=%d errno=%d (peer coid=%d "
            "attached)\n",
            rc, errno, coid);
    fflush (stdout);
    void *ret;
    struct timespec ts;
    clock_gettime (CLOCK_REALTIME, &ts);
    ts.tv_sec += 3;
    int jrc = pthread_timedjoin (th, &ret, &ts);
    printf ("DESTROY-TEST join rc=%d (%s)\n", jrc,
            jrc == 0 ? "thread exited" : "THREAD STILL BLOCKED");
    fflush (stdout);
    return 0;
}

int main (int argc, char **argv)
{
    if (argc >= 3 && strcmp (argv[1], "server") == 0)
        return run_server (argv[2]);
    if (argc >= 3 && strcmp (argv[1], "client") == 0)
        return run_client (argv[2], argc >= 4 && strcmp (argv[3], "die") == 0);
    if (argc >= 2 && strcmp (argv[1], "destroy") == 0)
        return run_destroy_test ();
    fprintf (stderr, "usage: %s server|client <name> [die] | destroy\n",
             argv[0]);
    return 2;
}
