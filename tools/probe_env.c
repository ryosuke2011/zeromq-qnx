/* Environment probes for the two upstream-suite failures on QNX 8.0
 * (wave 4, 2026-12-12). See RESULTS.md section 6, wave 4.
 * Probe 1 (IPC): bind an AF_UNIX socket to a RELATIVE path like the
 *   test's ipc://tmpXXXXXX/ipc, then report what getsockname returns,
 *   whether the file exists, and what unlink yields.
 * Probe 2 (UDP): bind UDP to INADDR_ANY:0, getsockname, then sendto
 *   to the getsockname address (0.0.0.0) and to 127.0.0.1, reporting
 *   errno for each.
 * Build: qcc -V gcc_ntox86_64 -o probe_env probe_env.c -lsocket
 */
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <netinet/in.h>
#include <arpa/inet.h>

static void probe_ipc (void)
{
    char dir[] = "tmpPRBDIR";
    mkdir (dir, 0700);
    char path[128];
    snprintf (path, sizeof path, "%s/ipc", dir);

    int s = socket (AF_UNIX, SOCK_STREAM, 0);
    if (s < 0) { printf ("IPC socket failed errno=%d\n", errno); return; }
    struct sockaddr_un a;
    memset (&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    strncpy (a.sun_path, path, sizeof a.sun_path - 1);
    int rc = bind (s, (struct sockaddr *) &a, sizeof a);
    printf ("IPC bind(%s) rc=%d errno=%d\n", path, rc, errno);
    if (rc != 0) return;

    struct stat st;
    rc = stat (path, &st);
    printf ("IPC stat(path) after bind rc=%d errno=%d\n", rc, errno);

    struct sockaddr_un got;
    socklen_t len = sizeof got;
    memset (&got, 0, sizeof got);
    rc = getsockname (s, (struct sockaddr *) &got, &len);
    printf ("IPC getsockname rc=%d errno=%d sun_path='%s' len=%d\n",
            rc, errno, got.sun_path, (int) len);

    int c = socket (AF_UNIX, SOCK_STREAM, 0);
    rc = connect (c, (struct sockaddr *) &a, sizeof a);
    printf ("IPC connect rc=%d errno=%d\n", rc, errno);
    int acc = accept (s, NULL, NULL);
    printf ("IPC accept rc=%d errno=%d\n", acc, errno);
    if (acc >= 0) close (acc);
    if (c >= 0) close (c);

    rc = stat (path, &st);
    printf ("IPC stat(path) after client session rc=%d errno=%d\n", rc, errno);

    rc = unlink (path);
    printf ("IPC unlink(path) rc=%d errno=%d\n", rc, errno);
    close (s);
    rmdir (dir);
}

static void probe_udp (void)
{
    int r = socket (AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (r < 0) { printf ("UDP socket failed errno=%d\n", errno); return; }
    struct sockaddr_in a;
    memset (&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = INADDR_ANY;
    a.sin_port = 0;
    int rc = bind (r, (struct sockaddr *) &a, sizeof a);
    printf ("UDP bind(INADDR_ANY:0) rc=%d errno=%d\n", rc, errno);
    if (rc != 0) return;
    struct sockaddr_in got;
    socklen_t len = sizeof got;
    rc = getsockname (r, (struct sockaddr *) &got, &len);
    printf ("UDP getsockname rc=%d addr=%s port=%d\n", rc,
            inet_ntoa (got.sin_addr), (int) ntohs (got.sin_port));

    int s = socket (AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    char buf[10]; memset (buf, 1, sizeof buf);
    errno = 0;
    rc = sendto (s, buf, 10, 0, (struct sockaddr *) &got, sizeof got);
    printf ("UDP sendto(getsockname addr %s) rc=%d errno=%d (%s)\n",
            inet_ntoa (got.sin_addr), rc, errno, strerror (errno));

    struct sockaddr_in lo = got;
    lo.sin_addr.s_addr = inet_addr ("127.0.0.1");
    errno = 0;
    rc = sendto (s, buf, 10, 0, (struct sockaddr *) &lo, sizeof lo);
    printf ("UDP sendto(127.0.0.1) rc=%d errno=%d (%s)\n",
            rc, errno, strerror (errno));

    char data[16];
    rc = recv (r, data, sizeof data, MSG_DONTWAIT);
    printf ("UDP recv after loopback send rc=%d errno=%d\n", rc, errno);
    close (s);
    close (r);
}

int main (void)
{
    probe_ipc ();
    probe_udp ();
    return 0;
}
