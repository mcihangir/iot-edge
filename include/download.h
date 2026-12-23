/**
 * SPDX-License-Identifier: Apache-2.0
 * @file download.h
 * @brief Streaming download interface for callers with bounded memory.
 * @author Mehmet Cihangir
 * @date 2026-12-21
 */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/** @brief Parsed endpoint. Path borrows the caller's URL until return. */
struct download {
    char host[128];
    const char *path;
    uint16_t port;
    bool ftp;
    int64_t deadline;
    uint32_t generation;
    int status;
    int (*begin)(size_t size);
    int (*write)(const uint8_t *bytes, size_t count);
    uint8_t buffer[1024];
    size_t pos, end;
};

/**
 * @brief Validate a URL and borrow its path.
 * @param d Caller-owned transfer context.
 * @param url Absolute URL.
 * @return Zero on success or negative errno.
 */
int download_parse(struct download *d, const char *url);
/**
 * @brief Resolve, connect and run one attempt with route ownership.
 * @param d Caller-owned transfer context.
 * @return Zero on success or negative errno.
 */
int download_run(struct download *d);
