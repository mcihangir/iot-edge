/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file config_manager.h
 * @brief Public API for application configuration management.
 * @author Mehmet Cihangir
 * @date 2026-11-28
 */
#ifndef CONFIG_MANAGER_H_
#define CONFIG_MANAGER_H_

#include "config_types.h"

int config_manager_init(void);

/**
 * @brief Get a snapshot of the TCP client configuration.
 *
 * @param config Pointer to the destination configuration.
 * @return 0 on success, negative errno on failure.
 */
int config_manager_get_tcp_client(struct tcp_client_config *config);

/**
 * @brief Get a snapshot of the TCP server configuration.
 *
 * @param config Pointer to the destination configuration.
 * @return 0 on success, negative errno on failure.
 */
int config_manager_get_tcp_server(struct tcp_server_config *config);
    
/**
 * @brief Update the runtime TCP client configuration.
 *
 * Blocks until configuration initialization completes.
 *
 * @param config Pointer to the new TCP client configuration.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_manager_set_tcp_client(const struct tcp_client_config *config);

/**
 * @brief Update the runtime TCP server configuration.
 *
 * Blocks until configuration initialization completes.
 *
 * @param config Pointer to the new TCP server configuration.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_manager_set_tcp_server(const struct tcp_server_config *config);    

#endif /* CONFIG_MANAGER_H_ */