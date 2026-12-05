/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file app_io.h
 * @brief Application digital I/O interface.
 * @author Mehmet Cihangir
 * @date 2026-12-04
 */

#ifndef APP_IO_H_
#define APP_IO_H_

#include <stdint.h>
#include <zephyr/sys/util.h>

/* Digital I/O bit definitions */
#define APP_IO_BUTTON    BIT(0)

/**
 * @brief Initialize application digital I/O.
 *
 * @return 0 on success, negative errno on failure.
 */
int app_io_init(void);

/**
 * @brief Get current digital I/O states.
 *
 * @param state Pointer to the 32-bit I/O bitmap.
 *
 * @return 0 on success, negative errno on failure.
 */
int app_io_get(uint32_t *state);

#endif /* APP_IO_H_ */