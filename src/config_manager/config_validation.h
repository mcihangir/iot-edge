/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file config_validation.h
 * @brief Internal configuration validation API.
 * @author Mehmet Cihangir
 * @date 2026-11-29
 */

#ifndef CONFIG_VALIDATION_H
#define CONFIG_VALIDATION_H

#include "config_types.h"

/**
 * @brief Validate TCP client configuration.
 *
 * @param config Pointer to TCP client configuration.
 * @return 0 on success, negative errno on failure.
 */
int config_validate_tcp_client(const struct tcp_client_config *config);

/**
 * @brief Validate TCP server configuration.
 *
 * @param config Pointer to TCP server configuration.
 * @return 0 on success, negative errno on failure.
 */
int config_validate_tcp_server(const struct tcp_server_config *config);

/**
 * @brief Validate complete application configuration.
 *
 * @param config Pointer to application configuration.
 * @return 0 on success, negative errno on failure.
 */
int config_validate_app(const struct app_config *config);

#endif /* CONFIG_VALIDATION_H */