/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file json_schema.h
 * @brief Centralized JSON schemas and generic serialization interface.
 * @author Mehmet Cihangir
 * @date 2026-12-06
 */

#ifndef JSON_SCHEMA_H
#define JSON_SCHEMA_H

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

/** @brief Network selection policy JSON schema. */
extern const struct json_schema schema_config_network;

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