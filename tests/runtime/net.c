/* Sockets with AIX layouts (sockaddr_in with sin_len, addrinfo field order):
 * loopback TCP server/client, getaddrinfo, inet_pton/ntop, getsockname, poll. */
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int port;
static void *client(void *arg) {
    (void)arg;
    struct addrinfo hints = {0}, *ai = NULL;
    hints.ai_family = AF_INET; hints.ai_socktype = SOCK_STREAM;
    char ps[16]; snprintf(ps, sizeof ps, "%d", port);
    if (getaddrinfo("127.0.0.1", ps, &hints, &ai) != 0) return (void *)1;
    int s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    long bad = connect(s, ai->ai_addr, ai->ai_addrlen) != 0;
    freeaddrinfo(ai);
    if (!bad) bad = write(s, "ping", 4) != 4;
    char buf[8] = {0};
    if (!bad) bad = read(s, buf, sizeof buf) != 4 || memcmp(buf, "pong", 4);
    close(s);
    return (void *)bad;
}

int main(void) {
    int ok = 1;
    struct in_addr a; char txt[INET_ADDRSTRLEN];
    ok &= inet_pton(AF_INET, "10.1.2.3", &a) == 1 && strcmp(inet_ntop(AF_INET, &a, txt, sizeof txt), "10.1.2.3") == 0;
    int ls = socket(AF_INET, SOCK_STREAM, 0), one = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in sa; memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET; sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK); sa.sin_port = 0;
    ok &= bind(ls, (struct sockaddr *)&sa, sizeof sa) == 0 && listen(ls, 1) == 0;
    socklen_t len = sizeof sa;
    ok &= getsockname(ls, (struct sockaddr *)&sa, &len) == 0 && sa.sin_family == AF_INET;
    port = ntohs(sa.sin_port); ok &= port > 0;
    pthread_t t; pthread_create(&t, NULL, client, NULL);
    struct pollfd pfd = { ls, POLLIN, 0 };
    ok &= poll(&pfd, 1, 5000) == 1 && (pfd.revents & POLLIN);
    struct sockaddr_in peer; socklen_t pl = sizeof peer;
    int c = accept(ls, (struct sockaddr *)&peer, &pl);
    char buf[8] = {0};
    ok &= c >= 0 && read(c, buf, sizeof buf) == 4 && memcmp(buf, "ping", 4) == 0 && write(c, "pong", 4) == 4;
    ok &= peer.sin_family == AF_INET && peer.sin_addr.s_addr == htonl(INADDR_LOOPBACK);
    void *r; pthread_join(t, &r); ok &= r == NULL;
    close(c); close(ls);
    printf("%s net (port %d, peer %s)\n", ok ? "OK" : "FAIL", port, inet_ntop(AF_INET, &peer.sin_addr, txt, sizeof txt));
    return ok ? 0 : 1;
}
