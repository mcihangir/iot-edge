/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file config_types.h
 * @brief Application configuration type definitions.
 * @author Mehmet Cihangir
 * @date 2026-12-04
 */

#ifndef CONFIG_TYPES_H
#define CONFIG_TYPES_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Configuration service identifiers.
 */
enum config_id {
    CONFIG_TELEMETRY = 0,
    CONFIG_TCP_CLIENT,
    CONFIG_TCP_SERVER,
    CONFIG_MQTT_CLIENT,
    CONFIG_ID_COUNT
};

/**
 * @brief Telemetry configuration.
 */
struct telemetry_config {
    bool enabled;
    int32_t gnss_interval_ms;
    int32_t sensors_interval_ms;
    int32_t io_interval_ms;
    int32_t system_interval_ms;
};

/**
 * @brief TCP client configuration.
 */
struct tcp_client_config {
    bool enabled;
    char host[256];
    int32_t port;
    int32_t connect_timeout_ms;
    int32_t reconnect_interval_ms;
};

/**
 * @brief TCP server configuration.
 */
struct tcp_server_config {
    bool enabled;
    char bind_address[46];
    int32_t port;
    int32_t max_clients;
};

/**
 * @brief MQTT client configuration.
 */
struct mqtt_client_config {
    bool enabled;
    char host[128];
    int32_t port;
    char client_id[64];
    char publish_topic[128];
    char subscribe_topic[128];
    int32_t keepalive_sec;
    int32_t reconnect_interval_ms;
};

/**
 * @brief Complete application configuration.
 */
struct app_config {
    int32_t version;

    struct telemetry_config telemetry;
    struct tcp_client_config tcp_client;
    struct tcp_server_config tcp_server;
    struct mqtt_client_config mqtt_client;
};

#endif /* CONFIG_TYPES_H */