/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file config_manager.h
 * @brief Application configuration management interface.
 * @author Mehmet Cihangir
 * @date 2026-12-04
 */

#ifndef CONFIG_MANAGER_H
#define CONFIG_MANAGER_H

#include <stddef.h>
#include <zephyr/kernel.h>
#include "config_types.h"

/**
 * @brief Initialize configuration from default JSON.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_init(void);

/**
 * @brief Read service configuration as a C structure.
 *
 * @param id Configuration service identifier.
 * @param[out] data Destination configuration structure.
 * @param size Destination structure size.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_get(enum config_id id, void *data, size_t size);

#if defined(CONFIG_APP_CONFIG_RUNTIME)

/**
 * @brief Read service configuration in JSON format.
 *
 * @param service Configuration service name.
 * @param[out] buffer Destination JSON buffer.
 * @param size Destination buffer size.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_get_json(const char *service, char *buffer, size_t size);

/**
 * @brief Update service configuration from JSON.
 *
 * @param service Configuration service name.
 * @param[in,out] json Writable JSON input buffer.
 * @param length JSON input length.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_set_json(const char *service, char *json, size_t length);

/**
 * @brief Read an individual configuration field.
 *
 * @param service Configuration service name.
 * @param field Configuration field name.
 * @param[out] value Destination value buffer.
 * @param size Destination buffer size.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_get_field(const char *service, const char *field, char *value, size_t size);

/**
 * @brief Update an individual configuration field.
 *
 * @param service Configuration service name.
 * @param field Configuration field name.
 * @param value New field value as a string.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_set_field(const char *service, const char *field, const char *value);

/**
 * @brief Wait for a service configuration change.
 *
 * @param id Configuration service identifier.
 * @param timeout Maximum waiting time.
 *
 * @return true if configuration changed, otherwise false.
 */
bool config_wait_changed(enum config_id id, k_timeout_t timeout);

#endif /* CONFIG_APP_CONFIG_RUNTIME */

#endif /* CONFIG_MANAGER_H */