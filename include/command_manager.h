/**
 * SPDX-License-Identifier: Apache-2.0
 * @file command_manager.h
 * @brief Asynchronous JSON commands. Transports own all I/O.
 */
#ifndef IOT_EDGE_COMMAND_MANAGER_H
#define IOT_EDGE_COMMAND_MANAGER_H

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#define COMMAND_MAX_BYTES 255
#define COMMAND_REPLY_BYTES 144

struct command_reply {
    char json[COMMAND_REPLY_BYTES];
    uint32_t session;
    bool snapshot; /**< Latest asynchronous update for this route. */
    int (*after_send)(void); /**< Run once in thread context after a successful send. */
};

/** @brief Nonblocking sink. Copy the reply before returning. */
typedef int (*command_sink_t)(const struct command_reply *reply);

/** @brief Copy a frame and routing token. Returns zero on enqueue or a negative errno. */
int command_manager_submit(const void *data, size_t len, uint32_t session, command_sink_t sink);

#endif
