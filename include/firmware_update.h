/**
 * SPDX-License-Identifier: Apache-2.0
 * @file firmware_update.h
 * @brief Asynchronous full-image update requests and event listener.
 * @author Mehmet Cihangir
 * @date 2026-12-21
 */
#pragma once
#include <stdint.h>
#include <stdbool.h>

/** @brief One snapshot. The listener must copy any data it retains. */
struct update_event {
    uint32_t id;
    uint32_t session;
    const char *status;
    unsigned progress;
    int result;
    int protocol_code;
    bool ftp;
};

typedef void (*update_listener_t)(const struct update_event *event);

/**
 * @brief Reserve DFU and copy a request before queuing its acknowledgement.
 * @param url Absolute URL.
 * @param id Request identifier.
 * @param session Caller routing token.
 * @param listener Nonblocking status callback.
 * @return Zero on success or negative errno.
 */
int firmware_update_prepare(const char *url, uint32_t id, uint32_t session, update_listener_t listener);
/**
 * @brief Start a prepared transfer or cancel the reservation on queue failure.
 * @param queued True if the initial reply was queued.
 */
void firmware_update_start(bool queued);
/**
 * @brief Check the shared DFU guard.
 * @return True while DFU is reserved.
 */
bool firmware_update_busy(void);
