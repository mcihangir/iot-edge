/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file config_storage.h
 * @brief Internal persistent configuration storage interface.
 */

#ifndef CONFIG_STORAGE_H
#define CONFIG_STORAGE_H

#include <stddef.h>

/** @brief Apply a loaded service JSON record (mutable input). */
typedef int (*config_storage_load_cb)(const char *service, char *json, size_t length);

/** @brief Initialize the Settings backend. */
int config_storage_init(void);

/**
 * @brief Load service records using the supplied buffer and callback.
 * @note The caller serializes access; individual invalid records are skipped.
 * @return 0 on success, negative errno on detected storage failure.
 */
int config_storage_load(char *buffer, size_t size, config_storage_load_cb apply);

/**
 * @brief Persist one complete service JSON (without the null terminator).
 * @return 0 on success, negative errno on failure.
 */
int config_storage_save(const char *service, const char *json, size_t length);

#endif /* CONFIG_STORAGE_H */
