/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file config_types.h
 * @brief Application configuration type definitions.
 * @author Mehmet Cihangir
 * @date 2026-12-05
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
    CONFIG_UDP,
    CONFIG_HTTP_CLIENT,
    CONFIG_FTP_CLIENT,
    CONFIG_NETWORK_POLICY,
    CONFIG_ID_COUNT
};

/** @brief Eligibility and preference for one network interface. */
struct network_interface_config {
    bool enabled;
    int32_t priority; /**< 1..255, lower values take precedence. */
};

/** @brief Stored Wi-Fi profile. No adapter is required to edit it. */
struct wifi_config {
    bool enabled;
    int32_t priority;
    char ssid[33];
    char password[64];
    char security[9]; /**< open, wpa2_psk or wpa3_sae. */
};

/** @brief Cellular policy and stored packet data profile. */
struct cellular_config {
    bool enabled;
    int32_t priority;
    char apn[101];
    char username[64];
    char password[64];
    char authentication[5]; /**< none, pap or chap. */
};

/** @brief Network selection policy, independent of live link state. */
struct network_config {
    struct network_interface_config ethernet;
    struct wifi_config wifi;
    struct cellular_config cellular;
};

/**
 * @brief Telemetry configuration.
 */
struct telemetry_config {
    bool enabled;                   /**< Enable telemetry reporting. */
    int32_t gnss_interval_ms;        /**< GNSS report interval. */
    int32_t sensors_interval_ms;     /**< Sensor report interval. */
    int32_t io_interval_ms;          /**< I/O report interval. */
    int32_t system_interval_ms;      /**< System report interval. */
};

/**
 * @brief TCP client configuration.
 */
struct tcp_client_config {
    bool enabled;                   /**< Enable TCP client service. */
    char host[256];                  /**< Remote host address. */
    int32_t port;                    /**< Remote port. */
    int32_t connect_timeout_ms;      /**< Connection timeout. */
    int32_t reconnect_interval_ms;   /**< Reconnection interval. */
};

/**
 * @brief TCP server configuration.
 */
struct tcp_server_config {
    bool enabled;                   /**< Enable TCP server service. */
    char bind_address[46];           /**< Local bind address. */
    int32_t port;                    /**< Local listening port. */
    int32_t max_clients;             /**< Maximum connected clients. */
};

/**
 * @brief UDP configuration.
 */
struct udp_config {
    bool enabled;                   /**< Enable UDP service. */
    char host[256];                  /**< Destination host address. */
    int32_t port;                    /**< Destination port. */
    int32_t local_port;              /**< Local port, 0 for automatic. */
};

/**
 * @brief MQTT client configuration.
 */
struct mqtt_client_config {
    bool enabled;                   /**< Enable MQTT client service. */
    char host[128];                  /**< MQTT broker address. */
    int32_t port;                    /**< MQTT broker port. */
    char client_id[64];              /**< MQTT client identifier. */
    char username[64];
    char password[64];
    char publish_topic[128];         /**< Outbound message topic. */
    char subscribe_topic[128];       /**< Inbound message topic. */
    int32_t keepalive_sec;           /**< MQTT keepalive interval. */
    int32_t reconnect_interval_ms;   /**< Reconnection interval. */
};

/**
 * @brief HTTP client configuration.
 */
struct http_client_config {
    bool enabled;                   /**< Enable HTTP client service. */
    char url[256];                   /**< Remote server endpoint URL. */
    int32_t timeout_ms;              /**< HTTP request timeout. */
};

/**
 * @brief FTP client configuration.
 */
struct ftp_client_config {
    bool enabled;                   /**< Enable FTP client service. */
    char host[256];                  /**< FTP server address. */
    int32_t port;                    /**< FTP server port. */
    char username[64];               /**< FTP username. */
    char password[64];
    bool passive_mode;              /**< Enable passive FTP mode. */
    int32_t connect_timeout_ms;      /**< Connection timeout. */
};

/**
 * @brief Complete application configuration.
 */
struct app_config {
    int32_t version;                 /**< Configuration format version. */

    struct network_config network;
    struct telemetry_config telemetry;
    struct tcp_client_config tcp_client;
    struct tcp_server_config tcp_server;
    struct udp_config udp;
    struct mqtt_client_config mqtt_client;
    struct http_client_config http_client;
    struct ftp_client_config ftp_client;
};

#endif /* CONFIG_TYPES_H */