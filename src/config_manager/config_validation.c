/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file config_validation.c
 * @brief Application configuration validation.
 * @author Mehmet Cihangir
 * @date 2026-11-29
 */

#include <errno.h>
#include <string.h>

#include <zephyr/logging/log.h>
#include <zephyr/net/socket.h>

#include "config_validation.h"

LOG_MODULE_REGISTER(config_validation, LOG_LEVEL_INF);

#define CONFIG_SUPPORTED_VERSION          1

#define CONFIG_PORT_MIN                   1
#define CONFIG_PORT_MAX                   65535

#define CONFIG_CONNECT_TIMEOUT_MIN_MS     1
#define CONFIG_CONNECT_TIMEOUT_MAX_MS     60000

#define CONFIG_RECONNECT_INTERVAL_MIN_MS  1
#define CONFIG_RECONNECT_INTERVAL_MAX_MS  3600000

#define CONFIG_MAX_CLIENTS_MIN            1
#define CONFIG_MAX_CLIENTS_MAX            10

/**
 * @brief Validate TCP client configuration.
 *
 * @param config Pointer to TCP client configuration.
 * @return 0 on success, negative errno on failure.
 */
int config_validate_tcp_client(const struct tcp_client_config *config)
{
    if (config == NULL) {
        return -EINVAL;
    }

    if (config->host[0] == '\0' || memchr(config->host, '\0', sizeof(config->host)) == NULL) {
        LOG_ERR("Invalid TCP client host");
        return -EINVAL;
    }

    if (config->port < CONFIG_PORT_MIN || config->port > CONFIG_PORT_MAX) {
        LOG_ERR("Invalid TCP client port: %d",
                config->port);
        return -ERANGE;
    }

    if (config->connect_timeout_ms < CONFIG_CONNECT_TIMEOUT_MIN_MS || config->connect_timeout_ms > CONFIG_CONNECT_TIMEOUT_MAX_MS) {
        LOG_ERR("Invalid TCP client connect timeout");
        return -ERANGE;
    }

    if (config->reconnect_interval_ms < CONFIG_RECONNECT_INTERVAL_MIN_MS || config->reconnect_interval_ms > CONFIG_RECONNECT_INTERVAL_MAX_MS) {
        LOG_ERR("Invalid TCP client reconnect interval");
        return -ERANGE;
    }

    return 0;
}

/**
 * @brief Validate TCP server configuration.
 *
 * @param config Pointer to TCP server configuration.
 * @return 0 on success, negative errno on failure.
 */
int config_validate_tcp_server(const struct tcp_server_config *config)
{
    struct in_addr addr;

    if (config == NULL) {
        return -EINVAL;
    }

    if (memchr(config->bind_address, '\0', sizeof(config->bind_address)) == NULL) {
        LOG_ERR("Invalid TCP server bind address string");
        return -EINVAL;
    }

    if (zsock_inet_pton(AF_INET, config->bind_address, &addr) != 1) {
        LOG_ERR("Invalid TCP server bind address");
        return -EINVAL;
    }

    if (config->port < CONFIG_PORT_MIN || config->port > CONFIG_PORT_MAX) {
        LOG_ERR("Invalid TCP server port: %d",
                config->port);
        return -ERANGE;
    }

    if (config->max_clients < CONFIG_MAX_CLIENTS_MIN || config->max_clients > CONFIG_MAX_CLIENTS_MAX) {
        LOG_ERR("Invalid TCP server max clients");
        return -ERANGE;
    }

    return 0;
}

/**
 * @brief Validate complete application configuration.
 *
 * @param config Pointer to application configuration.
 * @return 0 on success, negative errno on failure.
 */
int config_validate_app(const struct app_config *config)
{
    int ret;

    if (config == NULL) {
        return -EINVAL;
    }

    if (config->config_version != CONFIG_SUPPORTED_VERSION) {
        LOG_ERR("Unsupported configuration version: %d",
                config->config_version);
        return -EINVAL;
    }

    ret = config_validate_tcp_client(&config->tcp_client);
    if (ret != 0) {
        return ret;
    }

    ret = config_validate_tcp_server(&config->tcp_server);
    if (ret != 0) {
        return ret;
    }

    return 0;
}