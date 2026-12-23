/**
 * SPDX-License-Identifier: Apache-2.0
 * @file io.h
 * @brief Logical digital inputs and outputs. All calls are for thread context.
 */
#ifndef IOT_EDGE_IO_H
#define IOT_EDGE_IO_H

#include <stdbool.h>
#include <stdint.h>
#include <zephyr/kernel.h>

enum io_output_channel {
    IO_OUTPUT_1 = 1,
    IO_OUTPUT_2 = 2,
};

/** @brief Initialize GPIOs once at startup. Healthy channels remain usable on error. */
int io_init(void);

/** @brief Read the input bitmap. Bit zero represents logical input 1. */
int io_get(uint32_t *state);

/** @brief Wait for input 1 to become active. A single consumer receives coalesced edges. */
int io_wait(k_timeout_t timeout);

/** @brief Set the logical state of a writable output. Reserved outputs return -EINVAL. */
int io_set(uint32_t channel, bool active);

/** @brief Toggle a local output atomically with respect to other output operations. */
int io_toggle(uint32_t channel);

#endif
