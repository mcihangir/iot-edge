/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file config_manager.c
 * @brief Centralized application configuration management.
 * @author Mehmet Cihangir
 * @date 2026-12-04
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>
#include <zephyr/data/json.h>
#include <errno.h>
#include <string.h>
#include <stdio.h>
#include <inttypes.h>
#include <stdlib.h>

#include "config_manager.h"
#include "config_schema.h"

LOG_MODULE_REGISTER(config_manager, LOG_LEVEL_INF);

/* Embedded default configuration */
static const char default_config_json[] = {
#include "default_config.inc"
    0x00
};

/* Runtime configuration storage */
static struct app_config runtime_config;

K_MUTEX_DEFINE(config_mutex);

/* Telemetry configuration descriptor */
static const struct json_obj_descr telemetry_fields[] = {
    JSON_OBJ_DESCR_PRIM(struct telemetry_config, enabled, JSON_TOK_TRUE),
    JSON_OBJ_DESCR_PRIM(struct telemetry_config, gnss_interval_ms, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct telemetry_config, sensors_interval_ms, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct telemetry_config, io_interval_ms, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct telemetry_config, system_interval_ms, JSON_TOK_NUMBER)
};

/* TCP client configuration descriptor */
static const struct json_obj_descr tcp_client_fields[] = {
    JSON_OBJ_DESCR_PRIM(struct tcp_client_config, enabled, JSON_TOK_TRUE),
    JSON_OBJ_DESCR_PRIM(struct tcp_client_config, host, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct tcp_client_config, port, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct tcp_client_config, connect_timeout_ms, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct tcp_client_config, reconnect_interval_ms, JSON_TOK_NUMBER)
};

/* TCP server configuration descriptor */
static const struct json_obj_descr tcp_server_fields[] = {
    JSON_OBJ_DESCR_PRIM(struct tcp_server_config, enabled, JSON_TOK_TRUE),
    JSON_OBJ_DESCR_PRIM(struct tcp_server_config, bind_address, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct tcp_server_config, port, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct tcp_server_config, max_clients, JSON_TOK_NUMBER)
};

/* MQTT client configuration descriptor */
static const struct json_obj_descr mqtt_client_fields[] = {
    JSON_OBJ_DESCR_PRIM(struct mqtt_client_config, enabled, JSON_TOK_TRUE),
    JSON_OBJ_DESCR_PRIM(struct mqtt_client_config, host, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct mqtt_client_config, port, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct mqtt_client_config, client_id, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct mqtt_client_config, publish_topic, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct mqtt_client_config, subscribe_topic, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct mqtt_client_config, keepalive_sec, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct mqtt_client_config, reconnect_interval_ms, JSON_TOK_NUMBER)
};

/* Default application configuration descriptor */
static const struct json_obj_descr app_config_fields[] = {
    JSON_OBJ_DESCR_PRIM(struct app_config, version, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_OBJECT(struct app_config, telemetry, telemetry_fields),
    JSON_OBJ_DESCR_OBJECT(struct app_config, tcp_client, tcp_client_fields),
    JSON_OBJ_DESCR_OBJECT(struct app_config, tcp_server, tcp_server_fields),
    JSON_OBJ_DESCR_OBJECT(struct app_config, mqtt_client, mqtt_client_fields)
};

/* Central configuration service table */
static const struct config_service config_services[] = {
    {
        .id = CONFIG_TELEMETRY,
        .name = "telemetry",
        .offset = offsetof(struct app_config, telemetry),
        .size = sizeof(struct telemetry_config),
        .fields = telemetry_fields,
        .field_count = ARRAY_SIZE(telemetry_fields)
    },
    {
        .id = CONFIG_TCP_CLIENT,
        .name = "tcp_client",
        .offset = offsetof(struct app_config, tcp_client),
        .size = sizeof(struct tcp_client_config),
        .fields = tcp_client_fields,
        .field_count = ARRAY_SIZE(tcp_client_fields)
    },
    {
        .id = CONFIG_TCP_SERVER,
        .name = "tcp_server",
        .offset = offsetof(struct app_config, tcp_server),
        .size = sizeof(struct tcp_server_config),
        .fields = tcp_server_fields,
        .field_count = ARRAY_SIZE(tcp_server_fields)
    },
    {
        .id = CONFIG_MQTT_CLIENT,
        .name = "mqtt_client",
        .offset = offsetof(struct app_config, mqtt_client),
        .size = sizeof(struct mqtt_client_config),
        .fields = mqtt_client_fields,
        .field_count = ARRAY_SIZE(mqtt_client_fields)
    }
};

/**
 * @brief Find a configuration service by its identifier.
 *
 * @param id Configuration service identifier.
 *
 * @return Service descriptor or NULL if not found.
 */
static const struct config_service *config_find_by_id(enum config_id id)
{
    for (size_t i = 0; i < ARRAY_SIZE(config_services); i++) {
        if (config_services[i].id == id) {
            return &config_services[i];
        }
    }

    return NULL;
}

/**
 * @brief Find a configuration service by its name.
 *
 * @param name Configuration service name.
 *
 * @return Service descriptor or NULL if not found.
 */
static const struct config_service *config_find_by_name(const char *name)
{
    if (name == NULL) {
        return NULL;
    }

    for (size_t i = 0; i < ARRAY_SIZE(config_services); i++) {
        if (strcmp(config_services[i].name, name) == 0) {
            return &config_services[i];
        }
    }

    return NULL;
}

/**
 * @brief Find a configuration field by its name.
 *
 * @param service Configuration service descriptor.
 * @param name Configuration field name.
 *
 * @return Field descriptor or NULL if not found.
 */
static const struct json_obj_descr *config_find_field(const struct config_service *service, const char *name)
{
    if (service == NULL || name == NULL) {
        return NULL;
    }

    for (size_t i = 0; i < service->field_count; i++) {
        if (strcmp(service->fields[i].field_name, name) == 0) {
            return &service->fields[i];
        }
    }

    return NULL;
}

/**
 * @brief Validate service configuration values.
 *
 * @param id Configuration service identifier.
 * @param data Pointer to configuration data.
 *
 * @return 0 on success, negative errno on failure.
 */
static int config_validate(enum config_id id, const void *data)
{
    switch (id) {
    case CONFIG_TELEMETRY: {
        const struct telemetry_config *cfg = data;

        if (cfg->gnss_interval_ms < 0 ||
            cfg->sensors_interval_ms < 0 ||
            cfg->io_interval_ms < 0 ||
            cfg->system_interval_ms < 0) {
            return -EINVAL;
        }

        break;
    }
    case CONFIG_TCP_CLIENT: {
        const struct tcp_client_config *cfg = data;

        if (cfg->host[0] == '\0') {
            return -EINVAL;
        }

        if (cfg->port < 1 || cfg->port > 65535) {
            return -EINVAL;
        }

        if (cfg->connect_timeout_ms < 100 || cfg->connect_timeout_ms > 60000) {
            return -EINVAL;
        }

        if (cfg->reconnect_interval_ms < 100 || cfg->reconnect_interval_ms > 3600000) {
            return -EINVAL;
        }

        break;
    }

    case CONFIG_TCP_SERVER: {
        const struct tcp_server_config *cfg = data;

        if (cfg->bind_address[0] == '\0') {
            return -EINVAL;
        }

        if (cfg->port < 1 || cfg->port > 65535) {
            return -EINVAL;
        }

        if (cfg->max_clients < 1 || cfg->max_clients > 10) {
            return -EINVAL;
        }

        break;
    }

    case CONFIG_MQTT_CLIENT: {
        const struct mqtt_client_config *cfg = data;

        if (cfg->host[0] == '\0' ||
            cfg->client_id[0] == '\0' ||
            cfg->publish_topic[0] == '\0' ||
            cfg->subscribe_topic[0] == '\0') {
            return -EINVAL;
        }

        if (cfg->port < 1 || cfg->port > 65535) {
            return -EINVAL;
        }

        if (cfg->keepalive_sec < 0 ||
            cfg->keepalive_sec > 65535) {
            return -EINVAL;
        }

        if (cfg->reconnect_interval_ms < 100 ||
            cfg->reconnect_interval_ms > 3600000) {
            return -EINVAL;
        }

        if (strpbrk(cfg->publish_topic, "+#") != NULL) {
            return -EINVAL;
        }

        break;
    }

    default:
        return -EINVAL;
    }

    return 0;
}

/**
 * @brief Initialize configuration from embedded default JSON.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_init(void)
{
    char json[sizeof(default_config_json)];
    int64_t result;
    int ret;

    memcpy(json, default_config_json, sizeof(json));

    memset(&runtime_config, 0, sizeof(runtime_config));

    result = json_obj_parse(json, sizeof(json) - 1, app_config_fields, ARRAY_SIZE(app_config_fields), &runtime_config);

    if (result < 0) {
        LOG_ERR("Default configuration parsing failed");
        return (int)result;
    }

    if (result != BIT64_MASK(ARRAY_SIZE(app_config_fields))) {
        LOG_ERR("Incomplete default configuration");
        return -EINVAL;
    }

    if (runtime_config.version != 1) {
        LOG_ERR("Unsupported configuration version");
        return -EINVAL;
    }

    for (size_t i = 0; i < ARRAY_SIZE(config_services); i++) {
        const struct config_service *service = &config_services[i];
        const void *data = (const uint8_t *)&runtime_config + service->offset;

        ret = config_validate(service->id, data);

        if (ret < 0) {
            LOG_ERR("Invalid configuration: %s", service->name);
            return ret;
        }
    }

    LOG_INF("Configuration initialized");

    return 0;
}

/**
 * @brief Get a copy of the specified service configuration.
 *
 * @param id Configuration service identifier.
 * @param data Output configuration structure.
 * @param size Size of the output structure.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_get(enum config_id id, void *data, size_t size)
{
    const struct config_service *service = config_find_by_id(id);

    if (service == NULL || data == NULL) {
        return -EINVAL;
    }

    if (size != service->size) {
        return -EINVAL;
    }

    k_mutex_lock(&config_mutex, K_FOREVER);

    memcpy(data, (const uint8_t *)&runtime_config + service->offset, service->size);

    k_mutex_unlock(&config_mutex);

    return 0;
}

#if defined(CONFIG_APP_CONFIG_RUNTIME)

/* Configuration change event */
K_EVENT_DEFINE(config_event);

BUILD_ASSERT(CONFIG_ID_COUNT <= 32, "Too many configuration services");


/* Temporary service configuration storage */
union config_buffer {
    struct telemetry_config telemetry;
    struct tcp_client_config tcp_client;
    struct tcp_server_config tcp_server;
    struct mqtt_client_config mqtt_client;
};

/**
 * @brief Check whether service configuration values have changed.
 *
 * @param descr Service configuration descriptor.
 * @param current Current configuration data.
 * @param updated Updated configuration data.
 *
 * @return true if configuration values differ, otherwise false.
 */
static bool config_has_changed(const struct config_service *descr, const void *current, const void *updated)
{
    for (size_t i = 0; i < descr->field_count; i++) {
        const struct json_obj_descr *field = &descr->fields[i];

        const void *old_value = (const uint8_t *)current + field->offset;
        const void *new_value = (const uint8_t *)updated + field->offset;

        if (field->type == JSON_TOK_STRING_BUF) {
            if (strcmp(old_value, new_value) != 0) {
                return true;
            }
        } else {
            if (memcmp(old_value, new_value, field->field.size) != 0) {
                return true;
            }
        }
    }

    return false;
}

/**
 * @brief Validate and commit updated service configuration.
 *
 * @param descr Service configuration descriptor.
 * @param current Current configuration data.
 * @param updated Updated configuration data.
 *
 * @return 1 if updated, 0 if unchanged, negative errno on failure.
 *
 * @note The caller must hold the configuration mutex.
 */
static int config_commit(const struct config_service *descr, void *current, const void *updated)
{
    int ret;

    ret = config_validate(descr->id, updated);

    if (ret < 0) {
        return ret;
    }

    if (!config_has_changed(descr, current, updated)) {
        return 0;
    }

    memcpy(current, updated, descr->size);

    return 1;
}

/**
 * @brief Publish a configuration change event.
 *
 * @param id Configuration service identifier.
 */
static void config_publish_event(enum config_id id)
{
    k_event_post(&config_event, BIT(id));
}

/**
 * @brief Encode service configuration into JSON format.
 *
 * @param service Configuration service name.
 * @param buffer Output JSON buffer.
 * @param size Output buffer size.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_get_json(const char *service, char *buffer, size_t size)
{
    const struct config_service *descr;
    const void *data;
    int ret;

    if (service == NULL || buffer == NULL || size == 0) {
        return -EINVAL;
    }

    descr = config_find_by_name(service);

    if (descr == NULL) {
        return -ENOENT;
    }

    data = (const uint8_t *)&runtime_config + descr->offset;

    k_mutex_lock(&config_mutex, K_FOREVER);

    ret = json_obj_encode_buf(descr->fields, descr->field_count, data, buffer, size);

    k_mutex_unlock(&config_mutex);

    return ret;
}

/**
 * @brief Update service configuration from JSON data.
 *
 * @param service Configuration service name.
 * @param json Mutable JSON input buffer.
 * @param length JSON input length.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_set_json(const char *service, char *json, size_t length)
{
    const struct config_service *descr;
    union config_buffer temporary;
    void *data;
    int64_t result;
    int ret;

    if (service == NULL || json == NULL || length == 0) {
        return -EINVAL;
    }

    descr = config_find_by_name(service);

    if (descr == NULL) {
        return -ENOENT;
    }

    if (descr->size > sizeof(temporary)) {
        return -EOVERFLOW;
    }

    data = (uint8_t *)&runtime_config + descr->offset;

    k_mutex_lock(&config_mutex, K_FOREVER);

    memcpy(&temporary, data, descr->size);

    result = json_obj_parse(json, length, descr->fields, descr->field_count, &temporary);

    if (result < 0) {
        ret = (int)result;
        goto exit;
    }

    if (result == 0) {
        ret = -EINVAL;
        goto exit;
    }

    ret = config_commit(descr, data, &temporary);

exit:
    k_mutex_unlock(&config_mutex);

    if (ret == 1) {
        config_publish_event(descr->id);
    }

    return ret < 0 ? ret : 0;
}

/**
 * @brief Get a configuration field as a string.
 *
 * @param service Configuration service name.
 * @param field Configuration field name.
 * @param value Output value buffer.
 * @param size Output buffer size.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_get_field(const char *service, const char *field, char *value, size_t size)
{
    const struct config_service *descr;
    const struct json_obj_descr *field_descr;
    const void *data;
    int ret;

    if (service == NULL || field == NULL || value == NULL || size == 0) {
        return -EINVAL;
    }

    descr = config_find_by_name(service);

    if (descr == NULL) {
        return -ENOENT;
    }

    field_descr = config_find_field(descr, field);

    if (field_descr == NULL) {
        return -ENOENT;
    }

    data = (const uint8_t *)&runtime_config + descr->offset + field_descr->offset;

    k_mutex_lock(&config_mutex, K_FOREVER);

    switch (field_descr->type) {
    case JSON_TOK_TRUE:
    case JSON_TOK_FALSE:
        ret = snprintf(value, size, "%s", *(const bool *)data ? "true" : "false");
        break;

    case JSON_TOK_NUMBER:
        ret = snprintf(value, size, "%" PRId32, *(const int32_t *)data);
        break;

    case JSON_TOK_STRING_BUF:
        ret = snprintf(value, size, "%s", (const char *)data);
        break;

    default:
        ret = -ENOTSUP;
        break;
    }

    k_mutex_unlock(&config_mutex);

    if (ret < 0) {
        return ret;
    }

    if ((size_t)ret >= size) {
        return -ENOSPC;
    }

    return 0;
}

/**
 * @brief Update a configuration field from a string value.
 *
 * @param service Configuration service name.
 * @param field Configuration field name.
 * @param value New field value as a string.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_set_field(const char *service, const char *field, const char *value)
{
    const struct config_service *descr;
    const struct json_obj_descr *field_descr;
    union config_buffer temporary;
    void *data;
    void *field_data;
    int ret;

    if (service == NULL || field == NULL || value == NULL) {
        return -EINVAL;
    }

    descr = config_find_by_name(service);

    if (descr == NULL) {
        return -ENOENT;
    }

    field_descr = config_find_field(descr, field);

    if (field_descr == NULL) {
        return -ENOENT;
    }

    if (descr->size > sizeof(temporary)) {
        return -EOVERFLOW;
    }

    data = (uint8_t *)&runtime_config + descr->offset;

    k_mutex_lock(&config_mutex, K_FOREVER);

    memcpy(&temporary, data, descr->size);

    field_data = (uint8_t *)&temporary + field_descr->offset;

    switch (field_descr->type) {
    case JSON_TOK_TRUE:
    case JSON_TOK_FALSE:
        if (strcmp(value, "true") == 0 || strcmp(value, "1") == 0) {
            *(bool *)field_data = true;
        } else if (strcmp(value, "false") == 0 || strcmp(value, "0") == 0) {
            *(bool *)field_data = false;
        } else {
            ret = -EINVAL;
            goto exit;
        }

        break;

    case JSON_TOK_NUMBER: {
        char *end;
        long number;

        errno = 0;
        number = strtol(value, &end, 10);

        if (end == value || *end != '\0') {
            ret = -EINVAL;
            goto exit;
        }

        if (errno == ERANGE || number < INT32_MIN || number > INT32_MAX) {
            ret = -ERANGE;
            goto exit;
        }

        *(int32_t *)field_data = (int32_t)number;

        break;
    }

    case JSON_TOK_STRING_BUF: {
        size_t length = strlen(value);

        if (length >= field_descr->field.size) {
            ret = -ENOSPC;
            goto exit;
        }

        memset(field_data, 0, field_descr->field.size);
        memcpy(field_data, value, length + 1);

        break;
    }

    default:
        ret = -ENOTSUP;
        goto exit;
    }

    ret = config_commit(descr, data, &temporary);

exit:
    k_mutex_unlock(&config_mutex);

    if (ret == 1) {
        config_publish_event(descr->id);
    }

    return ret < 0 ? ret : 0;
}

/**
 * @brief Wait for a service configuration change.
 *
 * @param id Configuration service identifier.
 * @param timeout Maximum waiting time.
 *
 * @return true if configuration changed, otherwise false.
 */
bool config_wait_changed(enum config_id id, k_timeout_t timeout)
{
    uint32_t events;

    if ((unsigned int)id >= CONFIG_ID_COUNT) {
        return false;
    }

    events = k_event_wait_safe(&config_event, BIT(id), false, timeout);

    return events != 0;
}

#endif /* CONFIG_APP_CONFIG_RUNTIME */