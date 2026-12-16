/* SPDX-License-Identifier: Apache-2.0 */
/** @file Linux loopback check of the application close policy with socket aliases. */
#include <arpa/inet.h>
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/socket.h>

#define net_linger linger
#define zsock_setsockopt setsockopt
#define ZSOCK_SOL_SOCKET SOL_SOCKET
#define ZSOCK_SO_LINGER SO_LINGER
#define LOG_WRN(...) assert(0)

static uint32_t network_manager_generation(void) { return 7; }
#include "close.inc"

int main(void)
{
    struct sockaddr_in addr = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    socklen_t len = sizeof(addr);
    int server = socket(AF_INET, SOCK_STREAM, 0);

    assert(server >= 0 && bind(server, (void *)&addr, len) == 0);
    assert(getsockname(server, (void *)&addr, &len) == 0 && listen(server, 1) == 0);
    for (int i = 0; i < 100; ++i) {
        int fd = socket(AF_INET, SOCK_STREAM, 0);
        assert(fd >= 0 && connect(fd, (void *)&addr, len) == 0);
        int peer = accept(server, NULL, NULL);
        assert(peer >= 0);
        int stale = i % 2;
        network_manager_prepare_tcp_close(fd, stale ? 6 : 7);
        struct linger opt;
        socklen_t size = sizeof(opt);
        assert(getsockopt(fd, SOL_SOCKET, SO_LINGER, &opt, &size) == 0);
        assert(!!opt.l_onoff == stale && (!stale || opt.l_linger == 0));
        assert(close(fd) == 0);
        char ch;
        int n = recv(peer, &ch, 1, 0);
        assert(stale ? (n == -1 && errno == ECONNRESET) : n == 0);
        assert(close(peer) == 0);
    }
    assert(close(server) == 0);
    puts("PASS Linux loopback: 50 normal EOF and 50 stale-route resets");
}
