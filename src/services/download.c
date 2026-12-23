/**
 * SPDX-License-Identifier: Apache-2.0
 * @file download.c
 * @brief IPv4 endpoint parsing, route ownership and deadline management.
 * @author Mehmet Cihangir
 * @date 2026-12-21
 */
#include "download_internal.h"
#include "network_manager.h"
#include <zephyr/sys/fdtable.h>

/**
 * @brief Parse unsigned decimal digits with an upper bound.
 * @param p Input bytes or cursor.
 * @param limit Maximum accepted value.
 * @param out Output storage.
 * @return Zero on success or negative errno.
 */
int dl_number(const char **p, uint32_t limit, uint32_t *out)
{
    const char *s = *p;
    uint32_t n = 0;

    while (*s >= '0' && *s <= '9') {
        unsigned digit = *s++ - '0';
        if (digit > limit || n > (limit - digit) / 10U) {
            return -ERANGE;
        }
        n = n * 10U + digit;
    }
    if (s == *p) {
        return -EINVAL;
    }
    *p = s;
    *out = n;
    return 0;
}

/**
 * @brief Validate a URL and borrow its path.
 * @param d Caller-owned transfer context.
 * @param url Absolute URL.
 * @return Zero on success or negative errno.
 */
int download_parse(struct download *d, const char *url)
{
    if (!d || !url) {
        return -EINVAL;
    }
    d->path = NULL;
    d->ftp = !strncmp(url, "ftp://", 6);
    if (!d->ftp && strncmp(url, "http://", 7)) {
        return -ENOTSUP;
    }
    const char *host = url + (d->ftp ? 6 : 7);
    const char *s = host;
    uint32_t port = d->ftp ? 21 : 80;

    while (*s && *s != ':' && *s != '/') {
        if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '-' || *s == '.')) {
            return -EINVAL;
        }
        s++;
    }
    size_t n = (size_t)(s - host);
    if (!n || n >= sizeof(d->host)) {
        return -EINVAL;
    }
    memcpy(d->host, host, n);
    d->host[n] = 0;
    if (*s == ':') {
        s++;
        if (dl_number(&s, 65535, &port) || !port) {
            return -EINVAL;
        }
    }
    if (*s != '/' || !s[1] || strlen(s) > 191) {
        return -EINVAL;
    }
    d->path = s;
    d->port = port;
    for (; *s; s++) {
        if (*s <= ' ' || *s > '~' || *s == '#' || *s == '\\' || (d->ftp && *s == '?')) {
            return -EINVAL;
        }
    }
    return 0;
}

/**
 * @brief Check the deadline and route generation.
 * @param d Caller-owned transfer context.
 * @return Zero on success or negative errno.
 */
static int check_route(struct download *d)
{
    if (k_uptime_get() >= d->deadline) {
        return -ETIMEDOUT;
    }
    return network_manager_get_state() == NETWORK_STATE_READY && network_manager_generation() == d->generation ? 0 : -ENETDOWN;
}

/**
 * @brief Poll in bounded slices while the route is valid.
 * @param d Caller-owned transfer context.
 * @param fd Connected socket.
 * @param events Requested readiness bits.
 * @param until Absolute uptime limit in milliseconds.
 * @return Zero on success or negative errno.
 */
static int wait_fd(struct download *d, int fd, short events, int64_t until)
{
    struct zsock_pollfd p = { .fd = fd, .events = events };
    for (;;) {
        int rc = check_route(d);
        int64_t left = MIN(until, d->deadline) - k_uptime_get();
        if (rc || left <= 0) {
            return rc ? rc : -ETIMEDOUT;
        }
        p.revents = 0;
        rc = zsock_poll(&p, 1, (int)MIN(left, 500));
        if (rc > 0) {
            if (p.revents & events) {
                return check_route(d);
            }
            return -ECONNRESET;
        }
        if (rc < 0 && errno != EINTR) {
            return -errno;
        }
    }
}

/**
 * @brief Open a nonblocking IPv4 stream with a ten second connect budget.
 * @param d Caller-owned transfer context.
 * @param peer Resolved server address.
 * @return Socket descriptor or negative errno.
 */
int dl_connect(struct download *d, const struct sockaddr_in *peer)
{
    int fd = zsock_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0) {
        return -errno;
    }
    int rc = check_route(d);
    if (!rc && zsock_fcntl(fd, ZVFS_F_SETFL, ZVFS_O_NONBLOCK) < 0) {
        rc = -errno;
    }
    if (!rc && zsock_connect(fd, (const struct sockaddr *)peer, sizeof(*peer)) < 0) {
        rc = -errno;
        if (rc == -EINPROGRESS || rc == -EALREADY) {
            rc = wait_fd(d, fd, ZSOCK_POLLOUT, k_uptime_get() + 10000);
            if (!rc) {
                int error = 0;
                socklen_t len = sizeof(error);
                rc = zsock_getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &len) < 0 ? -errno : (error > 0 ? -error : error);
            }
        }
    }
    if (rc) {
        zsock_close(fd);
        return rc;
    }
    return fd;
}

/**
 * @brief Write the full command with a bounded send budget.
 * @param d Caller-owned transfer context.
 * @param fd Connected socket.
 * @param s NUL-terminated command.
 * @return Zero on success or negative errno.
 */
int dl_send(struct download *d, int fd, const char *s)
{
    int64_t until = k_uptime_get() + 15000;
    while (*s) {
        int rc = wait_fd(d, fd, ZSOCK_POLLOUT, until);
        if (rc) {
            return rc;
        }
        int n = zsock_send(fd, s, strlen(s), ZSOCK_MSG_DONTWAIT);
        if (n > 0) {
            s += n;
        } else if (!n || (errno != EAGAIN && errno != EINTR)) {
            return -ECONNRESET;
        }
    }
    return 0;
}

/**
 * @brief Receive a new fragment only when buffered data is exhausted.
 * @param d Caller-owned transfer context.
 * @param fd Connected socket.
 * @return Zero on success or negative errno.
 */
static int refill(struct download *d, int fd)
{
    int64_t until = k_uptime_get() + 15000;
    while (d->pos == d->end) {
        int rc = wait_fd(d, fd, ZSOCK_POLLIN, until);
        if (rc) {
            return rc;
        }
        int n = zsock_recv(fd, d->buffer, sizeof(d->buffer), ZSOCK_MSG_DONTWAIT);
        if (n > 0) {
            d->pos = 0;
            d->end = n;
        } else if (!n || (errno != EAGAIN && errno != EINTR)) {
            return -ECONNRESET;
        }
    }
    return 0;
}

/**
 * @brief Extract a CRLF line and retain bytes belonging to the next message.
 * @param d Caller-owned transfer context.
 * @param fd Connected socket.
 * @param line Response line buffer.
 * @param cap Buffer capacity in bytes.
 * @return Zero on success or negative errno.
 */
int dl_line(struct download *d, int fd, char *line, size_t cap)
{
    for (size_t i = 0; i < cap; i++) {
        int rc = refill(d, fd);
        if (rc) {
            return rc;
        }
        char c = d->buffer[d->pos++];
        if (c == '\n' && i && line[i - 1] == '\r') {
            line[i - 1] = 0;
            return 0;
        }
        if ((!c || c == '\n') || (i && line[i - 1] == '\r')) {
            return -EPROTO;
        }
        line[i] = c;
    }
    return -EMSGSIZE;
}

/**
 * @brief Deliver exactly the declared length to the stream callbacks.
 * @param d Caller-owned transfer context.
 * @param fd Connected socket.
 * @param remaining Advertised file length in bytes.
 * @return Zero on success or negative errno.
 */
int dl_body(struct download *d, int fd, size_t remaining)
{
    int rc = d->begin(remaining);
    while (!rc && remaining) {
        rc = refill(d, fd);
        if (rc) {
            break;
        }
        size_t n = d->end - d->pos;
        if (n > remaining) {
            return -EPROTO;
        }
        rc = d->write(d->buffer + d->pos, n);
        d->pos = d->end;
        remaining -= n;
    }
    return rc;
}

/**
 * @brief Resolve, connect and run one attempt with route ownership.
 * @param d Caller-owned transfer context.
 * @return Zero on success or negative errno.
 */
int download_run(struct download *d)
{
    if (!d || !d->begin || !d->write || !d->path) {
        return -EINVAL;
    }
    struct zsock_addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM };
    struct zsock_addrinfo *addr = NULL;
    struct sockaddr_in peer;
    char port[6];

    d->pos = d->end = d->status = 0;
    d->generation = network_manager_route_acquire();
    int rc = check_route(d);
    snprintf(port, sizeof(port), "%u", (unsigned)d->port);
    if (!rc && zsock_getaddrinfo(d->host, port, &hints, &addr)) {
        rc = -EHOSTUNREACH;
    }
    if (!rc) {
        if (!addr || addr->ai_addrlen < sizeof(peer)) {
            rc = -EHOSTUNREACH;
        } else {
            memcpy(&peer, addr->ai_addr, sizeof(peer));
        }
        if (addr) {
            zsock_freeaddrinfo(addr);
        }
    }
    if (!rc) {
        int fd = dl_connect(d, &peer);
        if (fd >= 0) {
            rc = d->ftp ? ftp_client_download(d, fd, peer) : http_client_download(d, fd);
            zsock_close(fd);
        } else {
            rc = fd;
        }
    }
    network_manager_route_release();
    return rc;
}
