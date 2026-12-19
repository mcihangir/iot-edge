/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file config_manager.c
 * @brief Centralized application configuration management.
 * @author Mehmet Cihangir
 * @date 2026-12-05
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
#include "network_manager.h"
#include "modem_manager.h"
#include "json_schema.h"

#if defined(CONFIG_APP_CONFIG_PERSISTENT)
#include "config_storage.h"
#endif

LOG_MODULE_REGISTER(config_manager, LOG_LEVEL_INF);

/* Embedded default configuration */
static const char default_config_json[] = {
#include "default_config.inc"
    0x00
};

/* Runtime configuration storage */
static struct app_config runtime_config;

K_MUTEX_DEFINE(config_mutex);

#if defined(CONFIG_APP_CONFIG_PERSISTENT)
/* Shared service JSON buffer, protected by config_mutex. */
#define CONFIG_STORAGE_JSON_SIZE 3072
static char storage_json[CONFIG_STORAGE_JSON_SIZE];

static void config_load_persistent(void);
#endif

/**
 * @brief Internal configuration service descriptor.
 */
struct config_service {
    enum config_id id;                /**< Service identifier. */
    const char *name;                 /**< Service name. */
    size_t offset;                    /**< Offset within application configuration. */
    size_t size;                      /**< Service configuration size. */
    const struct json_schema *schema; /**< Central JSON schema. */
};

/* Central configuration service table */
static const struct config_service config_services[] = {
    {
        .id = CONFIG_NETWORK_POLICY,
        .name = "network",
        .offset = offsetof(struct app_config, network),
        .size = sizeof(struct network_config),
        .schema = &schema_config_network
    },
    {
        .id = CONFIG_TELEMETRY,
        .name = "telemetry",
        .offset = offsetof(struct app_config, telemetry),
        .size = sizeof(struct telemetry_config),
        .schema = &schema_config_telemetry
    },
    {
        .id = CONFIG_TCP_CLIENT,
        .name = "tcp_client",
        .offset = offsetof(struct app_config, tcp_client),
        .size = sizeof(struct tcp_client_config),
        .schema = &schema_config_tcp_client
    },
    {
        .id = CONFIG_TCP_SERVER,
        .name = "tcp_server",
        .offset = offsetof(struct app_config, tcp_server),
        .size = sizeof(struct tcp_server_config),
        .schema = &schema_config_tcp_server
    },
    {
        .id = CONFIG_MQTT_CLIENT,
        .name = "mqtt_client",
        .offset = offsetof(struct app_config, mqtt_client),
        .size = sizeof(struct mqtt_client_config),
        .schema = &schema_config_mqtt_client
    },
    {
        .id = CONFIG_UDP,
        .name = "udp",
        .offset = offsetof(struct app_config, udp),
        .size = sizeof(struct udp_config),
        .schema = &schema_config_udp
    },
    {
        .id = CONFIG_HTTP_CLIENT,
        .name = "http_client",
        .offset = offsetof(struct app_config, http_client),
        .size = sizeof(struct http_client_config),
        .schema = &schema_config_http_client
    },
    {
        .id = CONFIG_FTP_CLIENT,
        .name = "ftp_client",
        .offset = offsetof(struct app_config, ftp_client),
        .size = sizeof(struct ftp_client_config),
        .schema = &schema_config_ftp_client
    }
};

BUILD_ASSERT(ARRAY_SIZE(config_services) == CONFIG_ID_COUNT,
             "Configuration service table is incomplete");

/**
 * @brief Find a configuration service by its identifier.
 *
 * @param[in] id Configuration service identifier.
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

#define PASSWORD_MASK "********"

/** @brief Validate an optional APN consisting of dot-separated labels. */
static bool valid_apn(const char *apn)
{
    size_t label = 0;

    if (!*apn) {
        return true;
    }
    for (const char *p = apn; *p; ++p) {
        char c = *p;

        if (c == '.') {
            if (!label || p[-1] == '-') {
                return false;
            }
            label = 0;
            continue;
        }
        if (!(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') && !(c == '-' && label)) {
            return false;
        }
        if (++label > 63) {
            return false;
        }
    }
    return label && apn[strlen(apn) - 1] != '-';
}

/** @brief Keep control characters out of shell output and future modem commands. */
static bool valid_credential(const char *value)
{
    for (const unsigned char *p = (const unsigned char *)value; *p; ++p) {
        if (*p < 32 || *p == 127) {
            return false;
        }
    }
    return true;
}

/** @brief Reserve the public mask for read-back only. */
static bool valid_password(const char *value)
{
    return valid_credential(value) && strcmp(value, PASSWORD_MASK) != 0;
}

/** @brief Accept incomplete stored profiles for older v1 records and staged edits. */
static bool valid_wifi(const struct wifi_config *wifi)
{
    if (!valid_credential(wifi->ssid) || !valid_password(wifi->password)) {
        return false;
    }
    if (!strcmp(wifi->security, "open")) {
        return !wifi->password[0];
    }
    if (!strcmp(wifi->security, "wpa2_psk")) {
        return !wifi->password[0] || strlen(wifi->password) >= 8;
    }
    return !strcmp(wifi->security, "wpa3_sae");
}

/**
 * @brief Validate service configuration values.
 *
 * @param[in] id Configuration service identifier.
 * @param[in] data Pointer to configuration data.
 *
 * @return 0 on success, negative errno on failure.
 */
static int config_validate(enum config_id id, const void *data)
{
    switch (id) {
    case CONFIG_NETWORK_POLICY: {
        const struct network_config *cfg = data;
        const struct cellular_config *cell = &cfg->cellular;
        const struct network_interface_config links[] = {
            cfg->ethernet,
            { .enabled = cfg->wifi.enabled, .priority = cfg->wifi.priority },
            { .enabled = cell->enabled, .priority = cell->priority }
        };
        const char *auth = cell->authentication;

        if (!valid_wifi(&cfg->wifi)) {
            return -EINVAL;
        }
        if (strcmp(auth, "none") && strcmp(auth, "pap") && strcmp(auth, "chap")) {
            return -EINVAL;
        }
        if (!valid_apn(cell->apn) || !valid_credential(cell->username) || !valid_password(cell->password)) {
            return -EINVAL;
        }

        for (size_t i = 0; i < ARRAY_SIZE(links); i++) {
            if (links[i].priority < 1 || links[i].priority > 255) {
                return -ERANGE;
            }
            for (size_t j = 0; j < i; j++) {
                if (links[i].enabled && links[j].enabled && links[i].priority == links[j].priority) {
                    return -EINVAL;
                }
            }
        }
        return 0;
    }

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

        if (cfg->connect_timeout_ms < 100 ||
            cfg->connect_timeout_ms > 60000) {
            return -EINVAL;
        }

        if (cfg->reconnect_interval_ms < 100 ||
            cfg->reconnect_interval_ms > 3600000) {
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

        if (!valid_credential(cfg->username) || !valid_password(cfg->password) || (cfg->password[0] && !cfg->username[0])) {
            return -EINVAL;
        }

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

    case CONFIG_UDP: {
        const struct udp_config *cfg = data;

        if (cfg->host[0] == '\0') {
            return -EINVAL;
        }

        if (cfg->port < 1 || cfg->port > 65535) {
            return -EINVAL;
        }

        if (cfg->local_port < 0 || cfg->local_port > 65535) {
            return -EINVAL;
        }

        break;
    }

    case CONFIG_HTTP_CLIENT: {
        const struct http_client_config *cfg = data;
        const char *host;

        /* Check supported URL schemes and a non-empty authority. */
        if (strncmp(cfg->url, "http://", 7) == 0) {
            host = cfg->url + 7;
        } else if (strncmp(cfg->url, "https://", 8) == 0) {
            host = cfg->url + 8;
        } else {
            return -EINVAL;
        }

        if (*host == '\0' || *host == '/' ||
            *host == '?' || *host == '#' ||
            strpbrk(cfg->url, " \t\r\n") != NULL) {
            return -EINVAL;
        }

        if (cfg->timeout_ms < 100 ||
            cfg->timeout_ms > 60000) {
            return -EINVAL;
        }

        break;
    }

    case CONFIG_FTP_CLIENT: {
        const struct ftp_client_config *cfg = data;

        if (!valid_credential(cfg->username) || !valid_password(cfg->password)) {
            return -EINVAL;
        }

        if (cfg->host[0] == '\0' ||
            cfg->username[0] == '\0') {
            return -EINVAL;
        }

        if (cfg->port < 1 || cfg->port > 65535) {
            return -EINVAL;
        }

        if (cfg->connect_timeout_ms < 100 ||
            cfg->connect_timeout_ms > 60000) {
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
 * @brief Load and validate embedded default configuration.
 *
 * @return 0 on success, negative errno on failure.
 */
static int config_load_defaults(void)
{
    char json[sizeof(default_config_json)];
    int64_t result;
    int ret;

    memcpy(json, default_config_json, sizeof(json));

    memset(&runtime_config, 0, sizeof(runtime_config));

    result = json_decode(&schema_config_app,
                         json,
                         sizeof(json) - 1,
                         &runtime_config);

    if (result < 0) {
        LOG_ERR("Default configuration parsing failed");
        return (int)result;
    }

    if ((uint64_t)result != BIT64_MASK(schema_config_app.field_count)) {
        LOG_ERR("Incomplete default configuration");
        return -EINVAL;
    }

    if (runtime_config.version != 1) {
        LOG_ERR("Unsupported configuration version");
        return -EINVAL;
    }

    for (size_t i = 0; i < ARRAY_SIZE(config_services); i++) {
        const struct config_service *service = &config_services[i];

        const void *data =
            (const uint8_t *)&runtime_config + service->offset;

        ret = config_validate(service->id, data);

        if (ret < 0) {
            LOG_ERR("Invalid configuration: %s", service->name);
            return ret;
        }
    }

    return 0;
}

/** @brief Initialize defaults and overlay available persistent records. */
int config_init(void)
{
    int ret;

    k_mutex_lock(&config_mutex, K_FOREVER);
    ret = config_load_defaults();
    if (ret == 0) {
#if defined(CONFIG_APP_CONFIG_PERSISTENT)
        config_load_persistent();
#endif
        LOG_INF("Configuration initialized");
    }
    k_mutex_unlock(&config_mutex);

    return ret;
}

/**
 * @brief Get a copy of the specified service configuration.
 *
 * @param[in] id Configuration service identifier.
 * @param[out] data Output configuration structure.
 * @param[in] size Size of the output structure.
 *
 * @return 0 on success, negative errno on failure.
 */
static int config_snapshot(enum config_id id, void *data, size_t size, k_timeout_t timeout)
{
    const struct config_service *service = config_find_by_id(id);

    if (service == NULL || data == NULL) {
        return -EINVAL;
    }

    if (size != service->size) {
        return -EINVAL;
    }

    if (k_mutex_lock(&config_mutex, timeout) != 0) {
        return -EAGAIN;
    }

    memcpy(data,
           (const uint8_t *)&runtime_config + service->offset,
           service->size);

    k_mutex_unlock(&config_mutex);

    return 0;
}

int config_get(enum config_id id, void *data, size_t size)
{
    return config_snapshot(id, data, size, K_FOREVER);
}

int config_try_get(enum config_id id, void *data, size_t size)
{
    return config_snapshot(id, data, size, K_NO_WAIT);
}

#if defined(CONFIG_APP_CONFIG_RUNTIME)

/* Configuration change event */
K_EVENT_DEFINE(config_event);

BUILD_ASSERT(CONFIG_ID_COUNT <= 32,
             "Too many configuration services");

/**
 * @brief Temporary service configuration storage.
 */
union config_buffer {
    struct network_config network;
    struct telemetry_config telemetry;
    struct tcp_client_config tcp_client;
    struct tcp_server_config tcp_server;
    struct mqtt_client_config mqtt_client;
    struct udp_config udp;
    struct http_client_config http_client;
    struct ftp_client_config ftp_client;
};

/* Serialized by config_mutex. Public reads and save verification never nest. */
static union config_buffer config_scratch;

/**
 * @brief Find a configuration service by its name.
 *
 * @param[in] name Configuration service name.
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

/** @brief Merge JSON into a temporary service configuration. */
static int config_decode_update(const struct config_service *descr, const void *current, char *json, size_t length, union config_buffer *temporary)
{
    int64_t result;

    if (descr->size > sizeof(*temporary)) {
        return -EOVERFLOW;
    }

    memcpy(temporary, current, descr->size);
    result = json_decode(descr->schema, json, length, temporary);
    if (result < 0) {
        return (int)result;
    }

    return result == 0 ? -EINVAL : 0;
}

#if defined(CONFIG_APP_CONFIG_PERSISTENT)
/** @brief Restore one service without saving or publishing an event. */
static int config_restore(const char *service, char *json, size_t length)
{
    const struct config_service *descr = config_find_by_name(service);
    union config_buffer temporary;
    void *data;
    int ret;

    if (descr == NULL) {
        return -ENOENT;
    }

    data = (uint8_t *)&runtime_config + descr->offset;
    ret = config_decode_update(descr, data, json, length, &temporary);
    if (ret < 0) {
        return ret;
    }

    ret = config_validate(descr->id, &temporary);
    if (ret < 0) {
        return ret;
    }

    memcpy(data, &temporary, descr->size);
    return 0;
}

/** @brief Initialize storage and restore records over validated defaults. */
static void config_load_persistent(void)
{
    int ret = config_storage_init();

    if (ret != 0) {
        LOG_ERR("Persistent configuration unavailable: %d", ret);
        return;
    }

    ret = config_storage_load(storage_json, sizeof(storage_json), config_restore);
    if (ret != 0) {
        LOG_WRN("Persistent configuration load incomplete: %d", ret);
    }
}
#endif /* CONFIG_APP_CONFIG_PERSISTENT */

/** @brief Resolve a dotted path to a scalar and its service-relative offset. */
static const struct json_obj_descr *config_find_field(const struct config_service *service, const char *name, size_t *offset)
{
    const struct json_obj_descr *fields = service->schema->fields;
    size_t count = service->schema->field_count;

    *offset = 0;
    while (*name != '\0') {
        const char *dot = strchr(name, '.');
        size_t length = dot ? (size_t)(dot - name) : strlen(name);
        size_t i;

        for (i = 0; i < count; i++) {
            if (strlen(fields[i].field_name) == length && strncmp(fields[i].field_name, name, length) == 0) {
                break;
            }
        }
        if (i == count) {
            return NULL;
        }
        *offset += fields[i].offset;
        if (fields[i].type != JSON_TOK_OBJECT_START) {
            return dot ? NULL : &fields[i];
        }
        if (!dot) {
            return NULL;
        }
        name = dot + 1;
        count = fields[i].object.sub_descr_len;
        fields = fields[i].object.sub_descr;
    }
    return NULL;
}

/** @brief Compare scalar values recursively, ignoring object padding. */
static bool config_fields_changed(const struct json_obj_descr *fields, size_t count, const uint8_t *current, const uint8_t *updated)
{
    for (size_t i = 0; i < count; i++) {
        const struct json_obj_descr *field = &fields[i];
        const uint8_t *before = current + field->offset;
        const uint8_t *after = updated + field->offset;

        if (field->type == JSON_TOK_OBJECT_START) {
            if (config_fields_changed(field->object.sub_descr, field->object.sub_descr_len, before, after)) {
                return true;
            }
        } else if (field->type == JSON_TOK_STRING_BUF) {
            if (strcmp((const char *)before, (const char *)after) != 0) {
                return true;
            }
        } else if (memcmp(before, after, field->field.size) != 0) {
            return true;
        }
    }
    return false;
}

/** @brief Check service values before saving or publishing a change. */
static bool config_has_changed(const struct config_service *descr, const void *current, const void *updated)
{
    return config_fields_changed(descr->schema->fields, descr->schema->field_count, current, updated);
}

#if defined(CONFIG_APP_CONFIG_PERSISTENT)
/** @brief Encode and verify that a service can be restored before saving. */
static int config_save_persistent(const struct config_service *descr, const void *updated)
{
    int64_t fields;
    int ret;

    ret = json_encode(descr->schema, updated, storage_json, sizeof(storage_json));
    if (ret <= 0) {
        LOG_ERR("Configuration encoding failed: %s (%d)", descr->name, ret);
        return -EIO;
    }

    /* Zephyr's fixed string decoder also limits the escaped input length. */
    memset(&config_scratch, 0, sizeof(config_scratch));
    fields = json_decode(descr->schema, storage_json, (size_t)ret, &config_scratch);
    if (fields < 0 || (uint64_t)fields != BIT64_MASK(descr->schema->field_count) || config_has_changed(descr, updated, &config_scratch)) {
        LOG_WRN("Configuration cannot be restored from JSON: %s", descr->name);
        return -EINVAL;
    }

    /* Decode may modify the buffer; encode again before writing. */
    ret = json_encode(descr->schema, updated, storage_json, sizeof(storage_json));
    if (ret <= 0) {
        return -EIO;
    }

    ret = config_storage_save(descr->name, storage_json, (size_t)ret);
    if (ret != 0) {
        LOG_ERR("Configuration save failed: %s (%d)", descr->name, ret);
        return -EIO;
    }

    LOG_INF("Configuration saved: %s", descr->name);
    return 0;
}
#endif

/**
 * @brief Validate and commit updated service configuration.
 *
 * @param[in] descr Service configuration descriptor.
 * @param[in,out] current Current configuration data.
 * @param[in] updated Updated configuration data.
 *
 * @return 1 if updated, 0 if unchanged, negative errno on failure.
 *
 * @note The caller must hold the configuration mutex.
 */
static int config_commit(const struct config_service *descr,
                         void *current,
                         const void *updated)
{
    int ret;

    ret = config_validate(descr->id, updated);

    if (ret < 0) {
        return ret;
    }

    if (!config_has_changed(descr, current, updated)) {
        return 0;
    }

#if defined(CONFIG_APP_CONFIG_PERSISTENT)
    ret = config_save_persistent(descr, updated);
    if (ret < 0) {
        return ret;
    }
#endif

    memcpy(current, updated, descr->size);

    return 1;
}

/**
 * @brief Publish a configuration change event.
 *
 * @param[in] id Configuration service identifier.
 */
static void config_publish_event(enum config_id id)
{
    k_event_post(&config_event, BIT(id));
    if (id == CONFIG_NETWORK_POLICY) {
#if defined(CONFIG_APP_NETWORKING)
        network_manager_refresh();
#endif
#if defined(CONFIG_APP_MODEM_MANAGER)
        modem_manager_refresh();
#endif
    }
}

/** @brief A fixed string named password is private at any nesting depth. */
static bool is_password(const struct json_obj_descr *field)
{
    return field->type == JSON_TOK_STRING_BUF && !strcmp(field->field_name, "password");
}

/** @brief Mask a public snapshot or restore masked fields from the current service on PUT. */
static void process_passwords(const struct json_obj_descr *fields, size_t count, uint8_t *out, const uint8_t *current)
{
    for (size_t i = 0; i < count; ++i) {
        const struct json_obj_descr *field = &fields[i];
        uint8_t *value = out + field->offset;
        const uint8_t *original = current ? current + field->offset : NULL;

        if (field->type == JSON_TOK_OBJECT_START) {
            process_passwords(field->object.sub_descr, field->object.sub_descr_len, value, original);
        } else if (is_password(field)) {
            if (!original && value[0]) {
                memset(value, 0, field->field.size);
                snprintf((char *)value, field->field.size, "%s", PASSWORD_MASK);
            } else if (original && !strcmp((char *)value, PASSWORD_MASK)) {
                memcpy(value, original, field->field.size);
            }
        }
    }
}

/**
 * @brief Encode service configuration into JSON format.
 *
 * @param[in] service Configuration service name.
 * @param[out] buffer Output JSON buffer.
 * @param[in] size Output buffer size.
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

    memcpy(&config_scratch, data, descr->size);
    process_passwords(descr->schema->fields, descr->schema->field_count, (uint8_t *)&config_scratch, NULL);
    ret = json_encode(descr->schema, &config_scratch, buffer, size);

    k_mutex_unlock(&config_mutex);

    return ret < 0 ? ret : 0;
}

/**
 * @brief Update service configuration from JSON data.
 *
 * @param[in] service Configuration service name.
 * @param[in,out] json Mutable JSON input buffer.
 * @param[in] length JSON input length.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_set_json(const char *service, char *json, size_t length)
{
    const struct config_service *descr;
    union config_buffer temporary;
    void *data;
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

    ret = config_decode_update(descr, data, json, length, &temporary);
    if (ret < 0) {
        goto exit;
    }

    /* Allow a GET response to be PUT back without replacing a secret. */
    process_passwords(descr->schema->fields, descr->schema->field_count, (uint8_t *)&temporary, data);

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
 * @param[in] service Configuration service name.
 * @param[in] field Configuration field name.
 * @param[out] value Output value buffer.
 * @param[in] size Output buffer size.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_get_field(const char *service,
                     const char *field,
                     char *value,
                     size_t size)
{
    const struct config_service *descr;
    const struct json_obj_descr *field_descr;
    size_t field_offset;
    const void *data;
    int ret;

    if (service == NULL || field == NULL ||
        value == NULL || size == 0) {
        return -EINVAL;
    }

    descr = config_find_by_name(service);

    if (descr == NULL) {
        return -ENOENT;
    }

    field_descr = config_find_field(descr, field, &field_offset);

    if (field_descr == NULL) {
        return -ENOENT;
    }

    data = (const uint8_t *)&runtime_config +
           descr->offset +
           field_offset;

    k_mutex_lock(&config_mutex, K_FOREVER);

    switch (field_descr->type) {
    case JSON_TOK_TRUE:
    case JSON_TOK_FALSE:
        ret = snprintf(value,
                       size,
                       "%s",
                       *(const bool *)data ? "true" : "false");
        break;

    case JSON_TOK_NUMBER:
        ret = snprintf(value,
                       size,
                       "%" PRId32,
                       *(const int32_t *)data);
        break;

    case JSON_TOK_STRING_BUF:
        if (is_password(field_descr) && *(const char *)data) {
            data = PASSWORD_MASK;
        }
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
 * @param[in] service Configuration service name.
 * @param[in] field Configuration field name.
 * @param[in] value New field value as a string.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_set_field(const char *service,
                     const char *field,
                     const char *value)
{
    const struct config_service *descr;
    const struct json_obj_descr *field_descr;
    size_t field_offset;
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

    field_descr = config_find_field(descr, field, &field_offset);

    if (field_descr == NULL) {
        return -ENOENT;
    }

    if (descr->size > sizeof(temporary)) {
        return -EOVERFLOW;
    }

    data = (uint8_t *)&runtime_config + descr->offset;

    k_mutex_lock(&config_mutex, K_FOREVER);

    memcpy(&temporary, data, descr->size);

    field_data = (uint8_t *)&temporary + field_offset;

    switch (field_descr->type) {
    case JSON_TOK_TRUE:
    case JSON_TOK_FALSE:
        if (strcmp(value, "true") == 0 ||
            strcmp(value, "1") == 0) {
            *(bool *)field_data = true;
        } else if (strcmp(value, "false") == 0 ||
                   strcmp(value, "0") == 0) {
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

        if (errno == ERANGE ||
            number < INT32_MIN ||
            number > INT32_MAX) {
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
 * @param[in] id Configuration service identifier.
 * @param[in] timeout Maximum waiting time.
 *
 * @return true if configuration changed, otherwise false.
 */
bool config_wait_changed(enum config_id id, k_timeout_t timeout)
{
    uint32_t events;

    if ((unsigned int)id >= CONFIG_ID_COUNT) {
        return false;
    }

    events = k_event_wait_safe(&config_event,
                               BIT(id),
                               false,
                               timeout);

    return events != 0;
}

#endif /* CONFIG_APP_CONFIG_RUNTIME */