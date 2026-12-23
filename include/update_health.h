/**
 * SPDX-License-Identifier: Apache-2.0
 * @file update_health.h
 * @brief Application startup and command channel health signals.
 * @author Mehmet Cihangir
 * @date 2026-12-23
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

struct update_outcome {
    uint32_t id;
    const char *status;
    int result;
};

/** @brief Signal completion of startup. Pass false on a required service error. */
void update_health_started(bool ok);
/** @brief Bind a transient session to the persistent command route identifier. */
void update_health_bind(uint32_t session, uint32_t route);
/** @brief Report a successful subscribed service cycle and collect a pending outcome. */
bool update_health_poll(uint32_t session, struct update_outcome *out);
/** @brief Invalidate the most recent heartbeat on disconnect. */
void update_health_offline(void);
