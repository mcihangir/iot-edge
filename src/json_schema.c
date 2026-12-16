/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file json_schema.c
 * @brief Centralized JSON schemas and generic serialization.
 * @author Mehmet Cihangir
 * @date 2026-12-06
 */

#include <errno.h>
#include <string.h>

#include <zephyr/sys/util.h>

#include "json_schema.h"
#include "data_types.h"
#include "config_types.h"

/* ============================================================
 * Telemetry JSON Descriptors
 * ============================================================ */

/**
 * @brief GNSS JSON field descriptors.
 */
static const struct json_obj_descr desc_json_gnss[] = {
    JSON_OBJ_DESCR_PRIM(struct gnss_data, type, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM(struct gnss_data, latitude_e6, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct gnss_data, longitude_e6, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct gnss_data, altitude_mm, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct gnss_data, speed_mm_s, JSON_TOK_UINT),
    JSON_OBJ_DESCR_PRIM(struct gnss_data, satellites, JSON_TOK_UINT),
    JSON_OBJ_DESCR_PRIM(struct gnss_data, fix, JSON_TOK_TRUE),
    JSON_OBJ_DESCR_PRIM(struct gnss_data, simulated, JSON_TOK_TRUE)
};

/**
 * @brief Sensors JSON field descriptors.
 */
static const struct json_obj_descr desc_json_sensors[] = {
    JSON_OBJ_DESCR_PRIM(struct sensors_data, type, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM(struct sensors_data, temperature_mc, JSON_TOK_NUMBER)
};

/**
 * @brief Digital I/O JSON field descriptors.
 */
static const struct json_obj_descr desc_json_io[] = {
    JSON_OBJ_DESCR_PRIM(struct io_data, type, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM(struct io_data, state, JSON_TOK_UINT)
};

/**
 * @brief System JSON field descriptors.
 */
static const struct json_obj_descr desc_json_system[] = {
    JSON_OBJ_DESCR_PRIM(struct system_data, type, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM(struct system_data, uptime_sec, JSON_TOK_UINT64),
    JSON_OBJ_DESCR_PRIM(struct system_data, app_version, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM(struct system_data, network_state, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct system_data, tcp_state, JSON_TOK_NUMBER)
};

/* ============================================================
 * Device Information JSON Descriptors
 * ============================================================ */

/**
 * @brief System information JSON field descriptors.
 */
static const struct json_obj_descr desc_json_system_info[] = {
    JSON_OBJ_DESCR_PRIM(struct system_info, device_name, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM(struct system_info, board, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM(struct system_info, mcu, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM(struct system_info, architecture, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM(struct system_info, os, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM(struct system_info, os_version, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM(struct system_info, app_version, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM(struct system_info, flash_kb, JSON_TOK_UINT),
    JSON_OBJ_DESCR_PRIM(struct system_info, ram_kb, JSON_TOK_UINT)
};

/**
 * @brief Service status JSON field descriptors.
 */
static const struct json_obj_descr desc_json_services[] = {
    JSON_OBJ_DESCR_PRIM_NAMED(struct services_status, "HTTP Server", http_server, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM_NAMED(struct services_status, "Network Manager", network_manager, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM_NAMED(struct services_status, "Temperature Sensor", temperature_sensor, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM_NAMED(struct services_status, "GNSS", gnss, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM_NAMED(struct services_status, "TCP Client", tcp_client, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM_NAMED(struct services_status, "TCP Server", tcp_server, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM_NAMED(struct services_status, "UDP", udp, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM_NAMED(struct services_status, "MQTT Client", mqtt_client, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM_NAMED(struct services_status, "HTTP Client", http_client, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM_NAMED(struct services_status, "FTP Client", ftp_client, JSON_TOK_STRING)
};

/**
 * @brief Device status JSON field descriptors.
 */
static const struct json_obj_descr desc_json_status[] = {
    JSON_OBJ_DESCR_PRIM(struct device_status, network, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM(struct device_status, uptime, JSON_TOK_UINT),
    JSON_OBJ_DESCR_PRIM(struct device_status, temperature_mc, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct device_status, temperature_valid, JSON_TOK_TRUE),
    JSON_OBJ_DESCR_PRIM(struct device_status, ip_address, JSON_TOK_STRING),
    JSON_OBJ_DESCR_OBJECT(struct device_status, services, desc_json_services)
};

/* ============================================================
 * Configuration JSON Descriptors
 * ============================================================ */

/** @brief Ethernet settings. */
static const struct json_obj_descr desc_json_interface[] = {
    JSON_OBJ_DESCR_PRIM(struct network_interface_config, enabled, JSON_TOK_TRUE),
    JSON_OBJ_DESCR_PRIM(struct network_interface_config, priority, JSON_TOK_NUMBER)
};

/** @brief Wi-Fi profile, including the private passphrase. */
static const struct json_obj_descr desc_json_wifi[] = {
    JSON_OBJ_DESCR_PRIM(struct wifi_config, enabled, JSON_TOK_TRUE),
    JSON_OBJ_DESCR_PRIM(struct wifi_config, priority, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct wifi_config, ssid, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct wifi_config, password, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct wifi_config, security, JSON_TOK_STRING_BUF)
};

/** @brief Cellular settings, including private storage fields. */
static const struct json_obj_descr desc_json_cellular[] = {
    JSON_OBJ_DESCR_PRIM(struct cellular_config, enabled, JSON_TOK_TRUE),
    JSON_OBJ_DESCR_PRIM(struct cellular_config, priority, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct cellular_config, apn, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct cellular_config, username, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct cellular_config, password, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct cellular_config, authentication, JSON_TOK_STRING_BUF)
};

/** @brief Nested network configuration. */
static const struct json_obj_descr desc_json_config_network[] = {
    JSON_OBJ_DESCR_OBJECT(struct network_config, ethernet, desc_json_interface),
    JSON_OBJ_DESCR_OBJECT(struct network_config, wifi, desc_json_wifi),
    JSON_OBJ_DESCR_OBJECT(struct network_config, cellular, desc_json_cellular)
};

/**
 * @brief Telemetry configuration JSON field descriptors.
 */
static const struct json_obj_descr desc_json_config_telemetry[] = {
    JSON_OBJ_DESCR_PRIM(struct telemetry_config, enabled, JSON_TOK_TRUE),
    JSON_OBJ_DESCR_PRIM(struct telemetry_config, gnss_interval_ms, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct telemetry_config, sensors_interval_ms, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct telemetry_config, io_interval_ms, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct telemetry_config, system_interval_ms, JSON_TOK_NUMBER)
};

/**
 * @brief TCP client configuration JSON field descriptors.
 */
static const struct json_obj_descr desc_json_config_tcp_client[] = {
    JSON_OBJ_DESCR_PRIM(struct tcp_client_config, enabled, JSON_TOK_TRUE),
    JSON_OBJ_DESCR_PRIM(struct tcp_client_config, host, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct tcp_client_config, port, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct tcp_client_config, connect_timeout_ms, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct tcp_client_config, reconnect_interval_ms, JSON_TOK_NUMBER)
};

/**
 * @brief TCP server configuration JSON field descriptors.
 */
static const struct json_obj_descr desc_json_config_tcp_server[] = {
    JSON_OBJ_DESCR_PRIM(struct tcp_server_config, enabled, JSON_TOK_TRUE),
    JSON_OBJ_DESCR_PRIM(struct tcp_server_config, bind_address, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct tcp_server_config, port, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct tcp_server_config, max_clients, JSON_TOK_NUMBER)
};

/**
 * @brief UDP configuration JSON field descriptors.
 */
static const struct json_obj_descr desc_json_config_udp[] = {
    JSON_OBJ_DESCR_PRIM(struct udp_config, enabled, JSON_TOK_TRUE),
    JSON_OBJ_DESCR_PRIM(struct udp_config, host, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct udp_config, port, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct udp_config, local_port, JSON_TOK_NUMBER)
};

/**
 * @brief MQTT client configuration JSON field descriptors.
 */
static const struct json_obj_descr desc_json_config_mqtt_client[] = {
    JSON_OBJ_DESCR_PRIM(struct mqtt_client_config, enabled, JSON_TOK_TRUE),
    JSON_OBJ_DESCR_PRIM(struct mqtt_client_config, host, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct mqtt_client_config, port, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct mqtt_client_config, client_id, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct mqtt_client_config, username, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct mqtt_client_config, password, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct mqtt_client_config, publish_topic, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct mqtt_client_config, subscribe_topic, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct mqtt_client_config, keepalive_sec, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct mqtt_client_config, reconnect_interval_ms, JSON_TOK_NUMBER)
};

/**
 * @brief HTTP client configuration JSON field descriptors.
 */
static const struct json_obj_descr desc_json_config_http_client[] = {
    JSON_OBJ_DESCR_PRIM(struct http_client_config, enabled, JSON_TOK_TRUE),
    JSON_OBJ_DESCR_PRIM(struct http_client_config, url, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct http_client_config, timeout_ms, JSON_TOK_NUMBER)
};

/**
 * @brief FTP client configuration JSON field descriptors.
 */
static const struct json_obj_descr desc_json_config_ftp_client[] = {
    JSON_OBJ_DESCR_PRIM(struct ftp_client_config, enabled, JSON_TOK_TRUE),
    JSON_OBJ_DESCR_PRIM(struct ftp_client_config, host, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct ftp_client_config, port, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct ftp_client_config, username, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct ftp_client_config, password, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct ftp_client_config, passive_mode, JSON_TOK_TRUE),
    JSON_OBJ_DESCR_PRIM(struct ftp_client_config, connect_timeout_ms, JSON_TOK_NUMBER)
};

/**
 * @brief Application configuration JSON field descriptors.
 */
static const struct json_obj_descr desc_json_config_app[] = {
    JSON_OBJ_DESCR_PRIM(struct app_config, version, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_OBJECT(struct app_config, network, desc_json_config_network),
    JSON_OBJ_DESCR_OBJECT(struct app_config, telemetry, desc_json_config_telemetry),
    JSON_OBJ_DESCR_OBJECT(struct app_config, tcp_client, desc_json_config_tcp_client),
    JSON_OBJ_DESCR_OBJECT(struct app_config, tcp_server, desc_json_config_tcp_server),
    JSON_OBJ_DESCR_OBJECT(struct app_config, udp, desc_json_config_udp),
    JSON_OBJ_DESCR_OBJECT(struct app_config, mqtt_client, desc_json_config_mqtt_client),
    JSON_OBJ_DESCR_OBJECT(struct app_config, http_client, desc_json_config_http_client),
    JSON_OBJ_DESCR_OBJECT(struct app_config, ftp_client, desc_json_config_ftp_client)
};

/* ============================================================
 * Telemetry JSON Schemas
 * ============================================================ */

/**
 * @brief GNSS JSON schema.
 */
const struct json_schema schema_gnss = {
    .fields = desc_json_gnss,
    .field_count = ARRAY_SIZE(desc_json_gnss)
};

/**
 * @brief Sensors JSON schema.
 */
const struct json_schema schema_sensors = {
    .fields = desc_json_sensors,
    .field_count = ARRAY_SIZE(desc_json_sensors)
};

/**
 * @brief Digital I/O JSON schema.
 */
const struct json_schema schema_io = {
    .fields = desc_json_io,
    .field_count = ARRAY_SIZE(desc_json_io)
};

/**
 * @brief System JSON schema.
 */
const struct json_schema schema_system = {
    .fields = desc_json_system,
    .field_count = ARRAY_SIZE(desc_json_system)
};

/* ============================================================
 * Device Information JSON Schemas
 * ============================================================ */

/**
 * @brief System information JSON schema.
 */
const struct json_schema schema_system_info = {
    .fields = desc_json_system_info,
    .field_count = ARRAY_SIZE(desc_json_system_info)
};

/**
 * @brief Device status JSON schema.
 */
const struct json_schema schema_status = {
    .fields = desc_json_status,
    .field_count = ARRAY_SIZE(desc_json_status)
};

/* ============================================================
 * Configuration JSON Schemas
 * ============================================================ */

/** @brief Network configuration JSON schema. */
const struct json_schema schema_config_network = {
    .fields = desc_json_config_network,
    .field_count = ARRAY_SIZE(desc_json_config_network)
};

/**
 * @brief Telemetry configuration JSON schema.
 */
const struct json_schema schema_config_telemetry = {
    .fields = desc_json_config_telemetry,
    .field_count = ARRAY_SIZE(desc_json_config_telemetry)
};

/**
 * @brief TCP client configuration JSON schema.
 */
const struct json_schema schema_config_tcp_client = {
    .fields = desc_json_config_tcp_client,
    .field_count = ARRAY_SIZE(desc_json_config_tcp_client)
};

/**
 * @brief TCP server configuration JSON schema.
 */
const struct json_schema schema_config_tcp_server = {
    .fields = desc_json_config_tcp_server,
    .field_count = ARRAY_SIZE(desc_json_config_tcp_server)
};

/**
 * @brief UDP configuration JSON schema.
 */
const struct json_schema schema_config_udp = {
    .fields = desc_json_config_udp,
    .field_count = ARRAY_SIZE(desc_json_config_udp)
};

/**
 * @brief MQTT client configuration JSON schema.
 */
const struct json_schema schema_config_mqtt_client = {
    .fields = desc_json_config_mqtt_client,
    .field_count = ARRAY_SIZE(desc_json_config_mqtt_client)
};

/**
 * @brief HTTP client configuration JSON schema.
 */
const struct json_schema schema_config_http_client = {
    .fields = desc_json_config_http_client,
    .field_count = ARRAY_SIZE(desc_json_config_http_client)
};

/**
 * @brief FTP client configuration JSON schema.
 */
const struct json_schema schema_config_ftp_client = {
    .fields = desc_json_config_ftp_client,
    .field_count = ARRAY_SIZE(desc_json_config_ftp_client)
};

/**
 * @brief Application configuration JSON schema.
 */
const struct json_schema schema_config_app = {
    .fields = desc_json_config_app,
    .field_count = ARRAY_SIZE(desc_json_config_app)
};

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
                size_t size)
{
    int ret;

    if (schema == NULL || schema->fields == NULL ||
        schema->field_count == 0 || data == NULL ||
        buffer == NULL || size == 0) {
        return -EINVAL;
    }

    ret = json_obj_encode_buf(schema->fields,
                              schema->field_count,
                              data,
                              buffer,
                              size);

    return ret < 0 ? ret : (int)strlen(buffer);
}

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
                    void *data)
{
    if (schema == NULL || schema->fields == NULL ||
        schema->field_count == 0 || schema->field_count >= 63 ||
        buffer == NULL || length == 0 || data == NULL) {
        return -EINVAL;
    }

    return json_obj_parse(buffer,
                          length,
                          schema->fields,
                          schema->field_count,
                          data);
}