/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file config_manager.h
 * @brief Application configuration management interface.
 * @author Mehmet Cihangir
 * @date 2026-12-05
 */

#ifndef CONFIG_MANAGER_H
#define CONFIG_MANAGER_H

#include <stdbool.h>
#include <stddef.h>

#include <zephyr/kernel.h>

#include "config_types.h"

/**
 * @brief Initialize defaults and restore saved configuration when enabled.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_init(void);

/** @brief Copy a snapshot without waiting for storage writes. Returns -EAGAIN if busy. */
int config_try_get(enum config_id id, void *data, size_t size);

/**
 * @brief Get a private service snapshot including unmasked credentials. Do not log it.
 *
 * @param[in]  id   Configuration service identifier.
 * @param[out] data Output configuration structure.
 * @param[in]  size Size of the output structure in bytes.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_get(enum config_id id,
               void *data,
               size_t size);

#if defined(CONFIG_APP_CONFIG_RUNTIME)

/**
 * @brief Encode service configuration into JSON format. All password fields are masked.
 *
 * @param[in]  service Configuration service name.
 * @param[out] buffer  Output JSON buffer.
 * @param[in]  size    Output buffer capacity in bytes,
 *                     including the null terminator.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_get_json(const char *service,
                    char *buffer,
                    size_t size);

/**
 * @brief Update service configuration from JSON data.
 *
 * @param[in]     service Configuration service name.
 * @param[in,out] json    Mutable JSON input buffer.
 * @param[in]     length  JSON input length in bytes.
 *
 * @note Eight asterisks preserve the corresponding password. An empty string clears it.
 * @note Fields not present in the JSON input retain their current values.
 * @note When persistence is enabled, changed service JSON is saved before RAM commit.
 * @note A configuration change event is published only if values change.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_set_json(const char *service,
                    char *json,
                    size_t length);

/**
 * @brief Get a configuration field as a string. All password fields are masked.
 *
 * @param[in]  service Configuration service name.
 * @param[in]  field   Configuration field name.
 * @param[out] value   Output value buffer.
 * @param[in]  size    Output buffer capacity in bytes,
 *                     including the null terminator.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_get_field(const char *service,
                     const char *field,
                     char *value,
                     size_t size);

/**
 * @brief Update a configuration field from a string value.
 *
 * @param[in] service Configuration service name.
 * @param[in] field   Configuration field name.
 * @param[in] value   New field value as a string.
 *
 * @note A configuration change event is published only if the value changes.
 * @note When persistence is enabled, changed service JSON is saved before RAM commit.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_set_field(const char *service,
                     const char *field,
                     const char *value);

/**
 * @brief Wait for a service configuration change event.
 *
 * @param[in] id      Configuration service identifier.
 * @param[in] timeout Maximum waiting time.
 *
 * @return true if a configuration change event was received,
 *         otherwise false.
 */
bool config_wait_changed(enum config_id id,
                         k_timeout_t timeout);

#endif /* CONFIG_APP_CONFIG_RUNTIME */

#endif /* CONFIG_MANAGER_H */