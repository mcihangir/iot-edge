/**
 * SPDX-License-Identifier: Apache-2.0
 * @file trial.h
 * @brief Internal boot supervision for downloaded images only.
 * @author Mehmet Cihangir
 * @date 2026-12-23
 */
#pragma once
#include <stdint.h>
#include <stdbool.h>

/** @brief Run once on the existing firmware worker before processing downloads. */
void trial_monitor(void);
/** @brief Capture the route while the request session is still current. */
int trial_capture(uint32_t session);
/** @brief Persist a validated candidate before changing the boot trailer. */
int trial_arm(uint32_t id);
/** @brief Clean up a failed request if TEST was never set. */
void trial_cancel(void);
/** @brief Reject non-increasing versions before any erase. */
int trial_check_version(const uint8_t *header);
