/**
 * SPDX-License-Identifier: Apache-2.0
 * @file http_client.c
 * @brief HTTP GET client for length-delimited, unencoded files.
 * @author Mehmet Cihangir
 * @date 2026-12-21
 */
#include "../download_internal.h"

/**
 * @brief Compare a header token to lowercase ASCII.
 * @param p ASCII token.
 * @param lower ASCII token.
 * @return True on an exact match.
 */
static bool header_is(const char *p, const char *lower)
{
    while (*lower) {
        char c = *p++;
        if (c >= 'A' && c <= 'Z') {
            c += 'a' - 'A';
        }
        if (c != *lower++) {
            return false;
        }
    }
    return !*p;
}

/**
 * @brief Request a fixed-length binary file.
 * @param d Caller-owned transfer context.
 * @param fd Connected socket.
 * @return Zero on success or negative errno.
 */
int http_client_download(struct download *d, int fd)
{
    char line[512];
    uint32_t length = 0;
    int n = snprintf(line, sizeof(line), "GET %s HTTP/1.1\r\nHost: %s:%u\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n",
                     d->path, d->host, (unsigned)d->port);
    if (n < 0 || (size_t)n >= sizeof(line)) {
        return -EMSGSIZE;
    }
    int rc = dl_send(d, fd, line);
    if (!rc) {
        rc = dl_line(d, fd, line, sizeof(line));
    }
    if (rc) {
        return rc;
    }
    if (strncmp(line, "HTTP/1.0 ", 9) && strncmp(line, "HTTP/1.1 ", 9)) {
        return -EPROTO;
    }
    const char *p = line + 9;
    uint32_t code;
    if (dl_number(&p, 599, &code) || p != line + 12 || (*p && *p != ' ') || code < 100) {
        return -EPROTO;
    }
    d->status = code;
    if (code != 200) {
        if (code >= 500 || code == 408 || code == 429) {
            return -EAGAIN;
        }
        return code == 404 ? -ENOENT : -EACCES;
    }
    for (int i = 0; i < 64; i++) {
        rc = dl_line(d, fd, line, sizeof(line));
        if (rc) {
            return rc;
        }
        if (!line[0]) {
            return length ? dl_body(d, fd, length) : -EPROTO;
        }
        char *colon = strchr(line, ':');
        if (!colon || colon == line || strcspn(line, " \t") < (size_t)(colon - line)) {
            return -EPROTO;
        }
        *colon = 0;
        p = colon + 1;
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (header_is(line, "content-length")) {
            if (length || dl_number(&p, UINT32_MAX, &length) || !length || *p) {
                return -EPROTO;
            }
        } else if (header_is(line, "transfer-encoding") || header_is(line, "content-range") || (header_is(line, "content-encoding") && !header_is(p, "identity"))) {
            return -ENOTSUP;
        }
    }
    return -EMSGSIZE;
}
