/* SPDX-License-Identifier: MPL-2.0 */
/*
 * probe_send_unblock.c - which mechanism releases a thread blocked
 * in MsgSendv rendezvous when the engine wants to tear down?
 *
 * A sender thread blocks in MsgSendv on a channel whose owner never
 * receives. The main thread then tries one release mechanism,
 * selected by argv[1]:
 *   1 = ConnectDetach(coid) from the owning process
 *   2 = pthread_kill(sender, SIGUSR1), handler without SA_RESTART
 *   3 = ChannelDestroy(chid) (server-side teardown, for reference)
 *
 * Prints one CASE line with the observed outcome. Run each case as
 * a separate process under an external timeout.
 */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <sys/netmgr.h>
#include <sys/neutrino.h>

static int g_chid = -1;
static int g_coid = -1;
static volatile int g_send_rc = -99;
static volatile int g_send_errno = 0;
static volatile int g_send_done = 0;

static void *sender_fn (void *arg_)
{
    (void) arg_;
    char buf[16] = "hello";
    iov_t siov;
    SETIOV (&siov, buf, sizeof (buf));
    char rbuf[8];
    iov_t riov;
    SETIOV (&riov, rbuf, sizeof (rbuf));
    const int rc = MsgSendv (g_coid, &siov, 1, &riov, 1);
    g_send_errno = errno;
    g_send_rc = rc;
    g_send_done = 1;
    return NULL;
}

static void usr_handler (int sig_)
{
    (void) sig_;
}

int main (int argc_, char *argv_[])
{
    if (argc_ < 2) {
        fprintf (stderr, "usage: %s <1|2|3>\n", argv_[0]);
        return 2;
    }
    const int mode = atoi (argv_[1]);

    struct sigaction sa;
    memset (&sa, 0, sizeof (sa));
    sa.sa_handler = usr_handler;
    sa.sa_flags = 0; /* no SA_RESTART */
    sigaction (SIGUSR1, &sa, NULL);

    g_chid = ChannelCreate (_NTO_CHF_DISCONNECT);
    if (g_chid == -1) {
        perror ("ChannelCreate");
        return 2;
    }
    g_coid = ConnectAttach (ND_LOCAL_NODE, 0, g_chid, _NTO_SIDE_CHANNEL, 0);
    if (g_coid == -1) {
        perror ("ConnectAttach");
        return 2;
    }

    pthread_t th;
    if (pthread_create (&th, NULL, sender_fn, NULL) != 0) {
        perror ("pthread_create");
        return 2;
    }
    delay (500); /* let the sender block in rendezvous */
    const int blocked_before = !g_send_done;

    int unblock_rc = 0;
    const char *name = "?";
    switch (mode) {
        case 1:
            name = "ConnectDetach";
            unblock_rc = ConnectDetach (g_coid);
            break;
        case 2:
            name = "pthread_kill-SIGUSR1";
            unblock_rc = pthread_kill (th, SIGUSR1);
            break;
        case 3:
            name = "ChannelDestroy";
            unblock_rc = ChannelDestroy (g_chid);
            break;
        default:
            fprintf (stderr, "bad mode\n");
            return 2;
    }

    int waited = 0;
    while (!g_send_done && waited < 2000) {
        delay (50);
        waited += 50;
    }
    printf ("CASE %s: blocked_before=%d unblock_rc=%d send_done=%d "
            "send_rc=%d errno=%d (%s) waited_ms=%d\n",
            name, blocked_before, unblock_rc, g_send_done, g_send_rc,
            g_send_errno, strerror (g_send_errno), waited);
    fflush (stdout);
    if (g_send_done) {
        pthread_join (th, NULL);
    }
    return g_send_done ? 0 : 1;
}
