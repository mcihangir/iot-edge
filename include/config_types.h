/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file config_types.h
 * @brief Application configuration data types.
 * @author Mehmet Cihangir
 * @date 2026-11-28
 */

#ifndef CONFIG_TYPES_H_
#define CONFIG_TYPES_H_

#include <stdbool.h>
#include <stdint.h>

#define CONFIG_HOST_MAX_LEN 256
#define CONFIG_BIND_ADDR_MAX_LEN 46

/**
 * @brief TCP client configuration.
 */
struct tcp_client_config {
    bool enabled;
    char host[CONFIG_HOST_MAX_LEN];
    int32_t port;
    int32_t connect_timeout_ms;
    int32_t reconnect_interval_ms;
};


/**
 * @brief TCP server configuration.
 */
struct tcp_server_config {
    bool enabled;
    char bind_address[CONFIG_BIND_ADDR_MAX_LEN];
    int32_t port;
    int32_t max_clients;
};

/**
 * @brief Root application configuration.
 */
struct app_config {
    int32_t config_version;

    struct tcp_client_config tcp_client;
    struct tcp_server_config tcp_server;
};

#endif /* CONFIG_TYPES_H_ */