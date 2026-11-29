/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file config_manager.c
 * @brief Application configuration management.
 * @author Mehmet Cihangir
 * @date 2026-11-28
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/data/json.h>
#include <string.h>
#include <errno.h>

#include "config_manager.h"
#include "config_types.h"
#include "descriptors/config_descriptors.h"
#include "config_validation.h"

/**
 * @brief Configuration initialization event flags.
 */
#define CONFIG_EVENT_READY  BIT(0)
#define CONFIG_EVENT_FAILED BIT(1)

LOG_MODULE_REGISTER(config_manager, LOG_LEVEL_INF);

#define CONFIG_REQUIRED_MASK ((1ULL << ARRAY_SIZE(app_config_descr)) - 1ULL)

/**
 * @brief Embedded default JSON configuration.
 */
static const char default_json[] = {
#include "default_config.inc"
    '\0'
};

/**
 * @brief Central runtime application configuration.
 */
static struct app_config runtime_config;

/**
 * @brief Mutex protecting the runtime configuration.
 */
K_MUTEX_DEFINE(config_mutex);

/**
 * @brief Configuration initialization event.
 */
K_EVENT_DEFINE(config_event);

/**
 * @brief Initialize the application configuration manager.
 *
 * @return 0 on success, negative error code on failure.
 */
int config_manager_init(void)
{
    char json_data[sizeof(default_json)];
    int64_t ret;
    int lock_ret;
    int validation_ret;

    memcpy(json_data, default_json, sizeof(default_json));

    LOG_INF("Default JSON size: %zu bytes",
            sizeof(default_json) - 1);

    LOG_INF("Runtime configuration size: %zu bytes",
            sizeof(runtime_config));


    lock_ret = k_mutex_lock(&config_mutex, K_FOREVER);
    if (lock_ret != 0) {
        k_event_post(&config_event, CONFIG_EVENT_FAILED);
        return lock_ret;
    }

    ret = json_obj_parse(json_data,
                        sizeof(json_data) - 1,
                        app_config_descr,
                        ARRAY_SIZE(app_config_descr),
                        &runtime_config);
    if (ret < 0) {
        k_mutex_unlock(&config_mutex);
        LOG_ERR("JSON parsing failed: %lld", (long long)ret);
        k_event_post(&config_event, CONFIG_EVENT_FAILED);
        return (int)ret;
    }
    LOG_INF("JSON parsing successful");

    /* Check required root configuration fields. */
    if ((uint64_t)ret != CONFIG_REQUIRED_MASK) {
        LOG_ERR("Missing required root configuration fields");
        k_mutex_unlock(&config_mutex);
        k_event_post(&config_event, CONFIG_EVENT_FAILED);
        return -EINVAL;
    }

    LOG_INF("Required root configuration fields validated");

    validation_ret = config_validate_app(&runtime_config);
    if (validation_ret != 0) {
        LOG_ERR("Configuration validation failed: %d", validation_ret);
        k_mutex_unlock(&config_mutex);
        k_event_post(&config_event, CONFIG_EVENT_FAILED);
        return validation_ret;
    }
    LOG_INF("Configuration validation successful");

    LOG_INF("JSON parse bitmask: 0x%llx",
            (unsigned long long)ret);

    LOG_INF("Config version: %d",
            runtime_config.config_version);

    LOG_INF("TCP Client enabled: %s",
            runtime_config.tcp_client.enabled ?
            "true" : "false");

    LOG_INF("TCP Client host: %s",
            runtime_config.tcp_client.host);

    LOG_INF("TCP Client port: %d",
            runtime_config.tcp_client.port);

    LOG_INF("TCP Client connect timeout: %d ms",
            runtime_config.tcp_client.connect_timeout_ms);

    LOG_INF("TCP Client reconnect interval: %d ms",
            runtime_config.tcp_client.reconnect_interval_ms);

    LOG_INF("TCP Server enabled: %s",
            runtime_config.tcp_server.enabled ?
            "true" : "false");

    LOG_INF("TCP Server bind address: %s",
            runtime_config.tcp_server.bind_address);

    LOG_INF("TCP Server port: %d",
            runtime_config.tcp_server.port);

    LOG_INF("TCP Server max clients: %d",
            runtime_config.tcp_server.max_clients);

    k_mutex_unlock(&config_mutex);

    LOG_INF("Configuration Manager initialized");

    k_event_post(&config_event, CONFIG_EVENT_READY);

    return 0;
}

/**
 * @brief Wait for configuration initialization to complete.
 *
 * @return 0 on success, negative errno on failure.
 */
static int config_manager_wait_ready(void)
{
    uint32_t events;

    events = k_event_wait(&config_event,
                          CONFIG_EVENT_READY |
                          CONFIG_EVENT_FAILED,
                          false,
                          K_FOREVER);

    if (events & CONFIG_EVENT_FAILED) {
        return -EIO;
    }

    return 0;
}

/**
 * @brief Get a snapshot of the TCP client configuration.
 *
 * Blocks until configuration initialization completes.
 *
 * @param config Pointer to the destination configuration.
 * @return 0 on success, negative errno on failure.
 */
int config_manager_get_tcp_client(struct tcp_client_config *config)
{
    int ret;

    if (config == NULL) {
        return -EINVAL;
    }

    ret = config_manager_wait_ready();
    if (ret != 0) {
        return ret;
    }

    ret = k_mutex_lock(&config_mutex, K_FOREVER);
    if (ret != 0) {
        return ret;
    }

    *config = runtime_config.tcp_client;

    k_mutex_unlock(&config_mutex);

    return 0;
}

/**
 * @brief Get a snapshot of the TCP server configuration.
 *
 * Blocks until configuration initialization completes.
 *
 * @param config Pointer to the destination configuration.
 * @return 0 on success, negative errno on failure.
 */
int config_manager_get_tcp_server(struct tcp_server_config *config)
{
    int ret;

    if (config == NULL) {
        return -EINVAL;
    }

    ret = config_manager_wait_ready();
    if (ret != 0) {
        return ret;
    }

    ret = k_mutex_lock(&config_mutex, K_FOREVER);
    if (ret != 0) {
        return ret;
    }

    *config = runtime_config.tcp_server;

    k_mutex_unlock(&config_mutex);

    return 0;
}

/**
 * @brief Update the runtime TCP client configuration.
 *
 * @param config Pointer to the new TCP client configuration.
 * @return 0 on success, negative errno on failure.
 */
int config_manager_set_tcp_client(const struct tcp_client_config *config)
{
    int ret;

    if (config == NULL) {
        return -EINVAL;
    }

    ret = config_manager_wait_ready();
    if (ret != 0) {
        return ret;
    }

    ret = config_validate_tcp_client(config);
    if (ret != 0) {
        return ret;
    }

    ret = k_mutex_lock(&config_mutex, K_FOREVER);
    if (ret != 0) {
        return ret;
    }

    runtime_config.tcp_client = *config;

    k_mutex_unlock(&config_mutex);

    LOG_INF("TCP Client configuration updated");

    return 0;
}

/**
 * @brief Update the runtime TCP server configuration.
 *
 * @param config Pointer to the new TCP server configuration.
 * @return 0 on success, negative errno on failure.
 */
int config_manager_set_tcp_server(const struct tcp_server_config *config)
{
    int ret;

    if (config == NULL) {
        return -EINVAL;
    }

    ret = config_manager_wait_ready();
    if (ret != 0) {
        return ret;
    }

    ret = config_validate_tcp_server(config);
    if (ret != 0) {
        return ret;
    }

    ret = k_mutex_lock(&config_mutex, K_FOREVER);
    if (ret != 0) {
        return ret;
    }

    runtime_config.tcp_server = *config;

    k_mutex_unlock(&config_mutex);

    LOG_INF("TCP Server configuration updated");

    return 0;
}