/**
 * SPDX-License-Identifier: Apache-2.0
 * @file download_internal.h
 * @brief Shared nonblocking socket helpers for HTTP and FTP.
 * @author Mehmet Cihangir
 * @date 2026-12-21
 */
#pragma once
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/net/socket.h>
#include "download.h"

/**
 * @brief Request a fixed-length binary file.
 * @param d Caller-owned transfer context.
 * @param fd Connected socket.
 * @return Zero on success or negative errno.
 */
int http_client_download(struct download *d, int fd);
/**
 * @brief Fetch a binary file and require a final positive completion.
 * @param d Caller-owned transfer context.
 * @param fd Connected socket.
 * @param peer Resolved server address.
 * @return Zero on success or negative errno.
 */
int ftp_client_download(struct download *d, int fd, struct sockaddr_in peer);
/**
 * @brief Open a nonblocking IPv4 stream with a ten second connect budget.
 * @param d Caller-owned transfer context.
 * @param peer Resolved server address.
 * @return Socket descriptor or negative errno.
 */
int dl_connect(struct download *d, const struct sockaddr_in *peer);
/**
 * @brief Write the full command with a bounded send budget.
 * @param d Caller-owned transfer context.
 * @param fd Connected socket.
 * @param s NUL-terminated command.
 * @return Zero on success or negative errno.
 */
int dl_send(struct download *d, int fd, const char *s);
/**
 * @brief Extract a CRLF line and retain bytes belonging to the next message.
 * @param d Caller-owned transfer context.
 * @param fd Connected socket.
 * @param line Response line buffer.
 * @param cap Buffer capacity in bytes.
 * @return Zero on success or negative errno.
 */
int dl_line(struct download *d, int fd, char *line, size_t cap);
/**
 * @brief Deliver exactly the declared length to the stream callbacks.
 * @param d Caller-owned transfer context.
 * @param fd Connected socket.
 * @param remaining Advertised file length in bytes.
 * @return Zero on success or negative errno.
 */
int dl_body(struct download *d, int fd, size_t remaining);
/**
 * @brief Parse unsigned decimal digits with an upper bound.
 * @param p Input bytes or cursor.
 * @param limit Maximum accepted value.
 * @param out Output storage.
 * @return Zero on success or negative errno.
 */
int dl_number(const char **p, uint32_t limit, uint32_t *out);
