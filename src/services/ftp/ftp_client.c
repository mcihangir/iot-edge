/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ftp_client.c
 * @brief Anonymous passive FTP client for binary files.
 * @author Mehmet Cihangir
 * @date 2026-12-21
 */
#include "../download_internal.h"

/**
 * @brief Send an optional command and parse a single or multiline FTP reply.
 * @param d Caller-owned transfer context.
 * @param fd Connected socket.
 * @param line Response line buffer.
 * @param verb FTP verb with separator or NULL.
 * @param arg FTP argument or NULL.
 * @return FTP reply code or negative errno.
 */
static int exchange(struct download *d, int fd, char *line, const char *verb, const char *arg)
{
    if (verb) {
        int n = snprintf(line, 512, "%s%s\r\n", verb, arg);
        if (n < 0 || n >= 512) {
            return -EMSGSIZE;
        }
        int rc = dl_send(d, fd, line);
        if (rc) {
            return rc;
        }
    }
    char prefix[4];
    for (int i = 0; i < 32; i++) {
        int rc = dl_line(d, fd, line, 512);
        if (rc) {
            return rc;
        }
        if (!i) {
            if (strlen(line) < 4 || (line[3] != '-' && line[3] != ' ')) {
                return -EPROTO;
            }
            memcpy(prefix, line, 3);
            prefix[3] = ' ';
        }
        if (!strncmp(line, prefix, 4)) {
            const char *p = line;
            uint32_t code;
            if (dl_number(&p, 599, &code) || p != line + 3 || code < 100) {
                return -EPROTO;
            }
            d->status = code;
            if (code >= 500) {
                return code == 550 ? -ENOENT : -EACCES;
            }
            return code >= 400 ? -EAGAIN : (int)code;
        }
    }
    return -EPROTO;
}

/**
 * @brief Extract only the data port from the PASV response.
 * @param line Response line buffer.
 * @return Port or negative errno.
 */
static int passive_port(const char *line)
{
    const char *p = strchr(line, '(');
    uint32_t v[6];
    if (!p) {
        return -EPROTO;
    }
    p++;
    for (unsigned i = 0; i < 6; i++) {
        if (dl_number(&p, 255, &v[i]) || *p++ != (i == 5 ? ')' : ',')) {
            return -EPROTO;
        }
    }
    int port = v[4] * 256 + v[5];
    return port >= 1024 ? port : -EPROTO;
}

/**
 * @brief Fetch a binary file and require a final positive completion.
 * @param d Caller-owned transfer context.
 * @param fd Connected socket.
 * @param peer Resolved server address.
 * @return Zero on success or negative errno.
 */
int ftp_client_download(struct download *d, int fd, struct sockaddr_in peer)
{
    char line[512];
    uint32_t length;
    int rc = exchange(d, fd, line, NULL, NULL);
    if (rc == 220) {
        rc = exchange(d, fd, line, "USER ", "anonymous");
    } else {
        return rc < 0 ? rc : -EPROTO;
    }
    if (rc == 331) {
        rc = exchange(d, fd, line, "PASS ", "iot-edge@example.invalid");
    }
    if (rc != 230) {
        return rc < 0 ? rc : -EPROTO;
    }
    rc = exchange(d, fd, line, "TYPE ", "I");
    if (rc != 200) {
        return rc < 0 ? rc : -EPROTO;
    }
    rc = exchange(d, fd, line, "SIZE ", d->path);
    if (rc != 213) {
        return rc < 0 ? rc : -EPROTO;
    }
    const char *p = line + 4;
    if (dl_number(&p, UINT32_MAX, &length) || *p || !length) {
        return -EPROTO;
    }
    rc = exchange(d, fd, line, "PASV", "");
    if (rc != 227) {
        return rc < 0 ? rc : -EPROTO;
    }
    int port = passive_port(line);
    if (port < 0) {
        return port;
    }
    /* Never follow a server-supplied address to another host. */
    peer.sin_port = htons((uint16_t)port);
    int data = dl_connect(d, &peer);
    if (data < 0) {
        return data;
    }
    rc = exchange(d, fd, line, "RETR ", d->path);
    if (rc == 125 || rc == 150) {
        /* Preserve a coalesced completion reply while reusing the data buffer. */
        size_t left = d->end - d->pos;
        if (left > sizeof(line)) {
            rc = -EMSGSIZE;
        } else {
            memcpy(line, d->buffer + d->pos, left);
            d->pos = d->end = 0;
            rc = dl_body(d, data, length);
            memcpy(d->buffer, line, left);
            d->pos = 0;
            d->end = left;
        }
    } else if (rc > 0) {
        rc = -EPROTO;
    }
    zsock_close(data);
    if (rc) {
        return rc;
    }
    rc = exchange(d, fd, line, NULL, NULL);
    return rc == 226 || rc == 250 ? 0 : (rc < 0 ? rc : -EPROTO);
}
