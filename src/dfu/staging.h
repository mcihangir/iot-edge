/**
 * SPDX-License-Identifier: Apache-2.0
 * @file staging.h
 * @brief Private contract for a single DFU writer.
 * @author Mehmet Cihangir
 * @date 2026-12-21
 */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/**
 * @brief Exclusively reserve a confirmed idle image pair.
 * @return Zero on success or negative errno.
 */
int dfu_reserve(void);
/**
 * @brief Release the image pair.
 */
void dfu_release(void);
/**
 * @brief Read the DFU reservation state.
 * @return True while DFU is reserved.
 */
bool dfu_busy(void);
/**
 * @brief Request TEST while holding the reservation.
 * @return Zero on success or negative errno.
 */
int dfu_schedule_locked(void);
/** @brief Reset only while REVERT is pending and the primary is unconfirmed. */
int dfu_revert_trial(void);
/**
 * @brief Check image size and the board-specific flash geometry.
 * @param length Declared image length.
 * @return Zero on success or negative errno.
 */
int stage_begin(size_t length);
/**
 * @brief Accumulate arbitrary fragments and pad only the last write.
 * @param p Input bytes or cursor.
 * @param n Byte count.
 * @return Zero on success or negative errno.
 */
int stage_write(const uint8_t *p, size_t n);
/**
 * @brief Check the on-flash body and commit the header last.
 * @param deadline Absolute uptime limit in milliseconds.
 * @return Zero on success or negative errno.
 */
int stage_finish(int64_t deadline);
/**
 * @brief Close the current attempt without changing boot flags.
 */
void stage_close(void);
