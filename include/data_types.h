/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file data_types.h
 * @brief Shared application data models.
 * @author Mehmet Cihangir
 * @date 2026-12-06
 */

#ifndef DATA_TYPES_H
#define DATA_TYPES_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief GNSS data model.
 */
struct gnss_data {
    const char *type;      /**< Message type identifier. */
    int32_t latitude_e6;   /**< Latitude in microdegrees. */
    int32_t longitude_e6;  /**< Longitude in microdegrees. */
    int32_t altitude_mm;   /**< Altitude in millimeters. */
    uint32_t speed_mm_s;   /**< Speed in millimeters per second. */
    uint32_t satellites;  /**< Number of satellites. */
    bool fix;              /**< GNSS fix validity. */
    bool simulated;        /**< Simulated data indicator. */
};

/**
 * @brief Sensor data model.
 */
struct sensors_data {
    const char *type;       /**< Message type identifier. */
    int32_t temperature_mc; /**< Temperature in millidegrees Celsius. */
};

/**
 * @brief Digital I/O data model.
 */
struct io_data {
    const char *type; /**< Message type identifier. */
    uint32_t state;   /**< Digital I/O state bitmap. */
};

/**
 * @brief System telemetry data model.
 */
struct system_data {
    const char *type;        /**< Message type identifier. */
    uint64_t uptime_sec;     /**< System uptime in seconds. */
    const char *app_version; /**< Application version. */
    int32_t network_state;   /**< Network connectivity state. */
    int32_t tcp_state;       /**< TCP client state. */
};

/**
 * @brief Read-only system information.
 */
struct system_info {
    const char *device_name;  /**< Device name. */
    const char *board;        /**< Target board. */
    const char *mcu;          /**< Microcontroller identifier. */
    const char *architecture; /**< Processor architecture. */
    const char *os;           /**< Operating system name. */
    const char *os_version;   /**< Operating system version. */
    const char *app_version;  /**< Application version. */
    uint32_t flash_kb;        /**< Flash capacity in kilobytes. */
    uint32_t ram_kb;          /**< RAM capacity in kilobytes. */
};

/**
 * @brief Service status data model.
 */
struct services_status {
    const char *http_server;        /**< HTTP server status. */
    const char *network_manager;    /**< Network manager status. */
    const char *temperature_sensor; /**< Temperature sensor status. */
    const char *gnss;               /**< GNSS status. */
    const char *tcp_client;         /**< TCP client status. */
    const char *tcp_server;         /**< TCP server status. */
    const char *udp;                /**< UDP service status. */
    const char *mqtt_client;        /**< MQTT client status. */
    const char *http_client;        /**< HTTP client status. */
    const char *ftp_client;         /**< FTP client status. */
};

/**
 * @brief Device status data model.
 */
struct device_status {
    const char *network;             /**< Network status. */
    uint32_t uptime;                 /**< System uptime in seconds. */
    int32_t temperature_mc;          /**< Temperature in millidegrees Celsius. */
    bool temperature_valid;          /**< Temperature measurement validity. */
    const char *ip_address;          /**< Device IPv4 address. */
    struct services_status services; /**< Service status information. */
};

#endif /* DATA_TYPES_H */