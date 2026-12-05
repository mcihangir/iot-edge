/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file json_schema.h
 * @brief Centralized JSON schemas and generic serialization interface.
 * @author Mehmet Cihangir
 * @date 2026-12-05
 */

#ifndef JSON_SCHEMA_H
#define JSON_SCHEMA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <zephyr/data/json.h>

/* ============================================================
 * Generic JSON Schema
 * ============================================================ */

/**
 * @brief Generic JSON schema descriptor.
 */
struct json_schema {
    const struct json_obj_descr *fields; /**< Descriptor array. */
    size_t field_count;                  /**< Number of descriptors. */
};

/* ============================================================
 * Data Structures
 * ============================================================ */

/**
 * @brief GNSS data model for JSON serialization.
 */
struct data_gnss {
    const char *type;       /**< Message type. */
    int32_t latitude_e6;    /**< Latitude in microdegrees. */
    int32_t longitude_e6;   /**< Longitude in microdegrees. */
    int32_t altitude_mm;    /**< Altitude in millimeters. */
    uint32_t speed_mm_s;    /**< Speed in millimeters per second. */
    uint32_t satellites;   /**< Number of satellites. */
    bool fix;              /**< GNSS fix validity. */
    bool simulated;        /**< Simulated data indicator. */
};

/**
 * @brief Sensor data model for JSON serialization.
 */
struct data_sensors {
    const char *type;       /**< Message type. */
    int32_t temperature_mc; /**< Temperature in millidegrees Celsius. */
};

/**
 * @brief Digital I/O data model for JSON serialization.
 */
struct data_io {
    const char *type; /**< Message type. */
    uint32_t state;   /**< Digital I/O state bitmap. */
};

/**
 * @brief System data model for JSON serialization.
 */
struct data_system {
    const char *type;        /**< Message type. */
    uint64_t uptime_sec;     /**< System uptime in seconds. */
    const char *app_version; /**< Application version. */
    int32_t network_state;   /**< Network connectivity state. */
    int32_t tcp_state;       /**< TCP client state. */
};

/**
 * @brief Service status data model.
 */
struct data_services {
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
 * @brief Device status data model for JSON serialization.
 */
struct data_status {
    const char *network;           /**< Network status. */
    uint32_t uptime;               /**< System uptime in seconds. */
    int32_t temperature_mc;        /**< Temperature in millidegrees Celsius. */
    bool temperature_valid;        /**< Temperature measurement validity. */
    const char *ip_address;        /**< Device IPv4 address. */
    struct data_services services; /**< Service status information. */
};

/* ============================================================
 * Telemetry JSON Schemas
 * ============================================================ */

/** @brief GNSS JSON schema. */
extern const struct json_schema schema_gnss;

/** @brief Sensors JSON schema. */
extern const struct json_schema schema_sensors;

/** @brief Digital I/O JSON schema. */
extern const struct json_schema schema_io;

/** @brief System JSON schema. */
extern const struct json_schema schema_system;

/* ============================================================
 * Device Information JSON Schemas
 * ============================================================ */

/** @brief System information JSON schema. */
extern const struct json_schema schema_system_info;

/** @brief Device status JSON schema. */
extern const struct json_schema schema_status;

/* ============================================================
 * Configuration JSON Schemas
 * ============================================================ */

/** @brief Telemetry configuration JSON schema. */
extern const struct json_schema schema_config_telemetry;

/** @brief TCP client configuration JSON schema. */
extern const struct json_schema schema_config_tcp_client;

/** @brief TCP server configuration JSON schema. */
extern const struct json_schema schema_config_tcp_server;

/** @brief UDP configuration JSON schema. */
extern const struct json_schema schema_config_udp;

/** @brief MQTT client configuration JSON schema. */
extern const struct json_schema schema_config_mqtt_client;

/** @brief HTTP client configuration JSON schema. */
extern const struct json_schema schema_config_http_client;

/** @brief FTP client configuration JSON schema. */
extern const struct json_schema schema_config_ftp_client;

/** @brief Application configuration JSON schema. */
extern const struct json_schema schema_config_app;

/* ============================================================
 * Public API
 * ============================================================ */

/**
 * @brief Encode a structure into a JSON string.
 *
 * @param[in]  schema JSON schema descriptor.
 * @param[in]  data   Pointer to the source structure matching the schema.
 * @param[out] buffer Output JSON buffer.
 * @param[in]  size   Output buffer capacity in bytes,
 *                    including the null terminator.
 *
 * @return JSON length excluding the null terminator on success,
 *         negative errno on failure.
 */
int json_encode(const struct json_schema *schema,
                const void *data,
                char *buffer,
                size_t size);

/**
 * @brief Decode a JSON string into a structure.
 *
 * @param[in]     schema JSON schema descriptor.
 * @param[in,out] buffer Mutable input JSON buffer.
 * @param[in]     length Input JSON length in bytes.
 * @param[in,out] data   Pointer to the destination structure matching
 *                       the schema.
 *
 * @note Parsing may modify the input buffer and destination.
 * @note Decoded string pointers may reference the input buffer.
 *
 * @return Decoded field bitmap on success,
 *         negative errno on failure.
 */
int64_t json_decode(const struct json_schema *schema,
                    char *buffer,
                    size_t length,
                    void *data);

#endif /* JSON_SCHEMA_H */