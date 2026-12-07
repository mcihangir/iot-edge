/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file config_storage.c
 * @brief Persistent service configuration storage using Zephyr Settings and NVS.
 * @author Mehmet Cihangir
 * @date 2026-12-07
 */

#include <zephyr/settings/settings.h>
#include <zephyr/logging/log.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "config_storage.h"

LOG_MODULE_REGISTER(config_storage, LOG_LEVEL_INF);

/* Persistent configuration namespace */
#define CONFIG_STORAGE_ROOT "iot_edge/v1"

/* Storage initialization state */
static bool storage_ready;

/**
 * @brief Persistent configuration loading context.
 */
struct config_load_context {
    char *buffer;                  /**< Shared JSON buffer. */
    size_t size;                   /**< JSON buffer capacity. */
    config_storage_load_cb apply;  /**< Configuration restore callback. */
    size_t restored_count;         /**< Number of restored configurations. */
    int error;                     /**< Storage read error. */
};

/**
 * @brief Initialize the persistent configuration storage.
 *
 * Initializes the Zephyr Settings subsystem and NVS backend.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_storage_init(void)
{
    int ret;

    ret = settings_subsys_init();

    storage_ready = (ret == 0);

    if (!storage_ready) {
        LOG_ERR("Persistent storage initialization failed: %d", ret);
        return ret;
    }

    LOG_INF("Persistent storage initialized");

    return 0;
}

/**
 * @brief Read and restore a single stored configuration.
 *
 * Called by the Zephyr Settings subsystem for each record
 * under the persistent configuration namespace.
 *
 * @param key Relative configuration key.
 * @param length Stored JSON data length.
 * @param read_cb Settings data read callback.
 * @param cb_arg Settings read callback argument.
 * @param param Configuration loading context.
 *
 * @return 0 to continue loading remaining records.
 */
static int config_storage_read(const char *key, size_t length, settings_read_cb read_cb, void *cb_arg, void *param)
{
    struct config_load_context *ctx = param;
    ssize_t count;
    int ret;

    if (key == NULL || key[0] == '\0' || strchr(key, '/') != NULL) {
        return 0;
    }

    if (length == 0 || length >= ctx->size) {
        LOG_WRN("Invalid stored configuration size: %s", key);
        return 0;
    }

    /* Read JSON data into the shared buffer */
    count = read_cb(cb_arg, ctx->buffer, length);

    if (count < 0 || (size_t)count != length) {
        LOG_WRN("Configuration read failed: %s (%d)", key, (int)count);
        ctx->error = count < 0 ? (int)count : -EIO;
        return 0;
    }

    LOG_DBG("Configuration read: %s (%zu bytes)", key, length);

    /* Reject invalid JSON strings containing embedded null characters */
    if (memchr(ctx->buffer, '\0', length) != NULL) {
        LOG_WRN("Invalid stored configuration: %s", key);
        return 0;
    }

    /* Null-terminate the JSON string */
    ctx->buffer[length] = '\0';

    /* Decode, validate and apply the configuration */
    ret = ctx->apply(key, ctx->buffer, length);

    if (ret == -ENOENT) {
        LOG_DBG("Ignoring unknown configuration: %s", key);
    } else if (ret < 0) {
        LOG_WRN("Invalid stored configuration: %s (%d)", key, ret);
    } else {
        ctx->restored_count++;

        LOG_INF("Configuration restored: %s (%zu bytes)", key, length);
    }

    return 0;
}

/**
 * @brief Load all stored service configurations.
 *
 * Iterates over the persistent configuration namespace and
 * restores each available service configuration using the
 * shared JSON buffer and the supplied callback.
 *
 * @param buffer Shared JSON buffer.
 * @param size JSON buffer capacity.
 * @param apply Configuration restore callback.
 *
 * @return 0 on success, negative errno on detected storage failure.
 */
int config_storage_load(char *buffer, size_t size, config_storage_load_cb apply)
{
    struct config_load_context ctx = {
        .buffer = buffer,
        .size = size,
        .apply = apply,
        .restored_count = 0,
        .error = 0
    };
    int ret;

    if (!storage_ready) {
        return -EIO;
    }

    if (buffer == NULL || size < 2 || apply == NULL) {
        return -EINVAL;
    }

    LOG_INF("Loading persistent configurations");

    /* Load all records under the configuration namespace */
    ret = settings_load_subtree_direct(CONFIG_STORAGE_ROOT, config_storage_read, &ctx);

    if (ret != 0 || ctx.error != 0) {
        ret = ret != 0 ? ret : ctx.error;

        LOG_WRN("Persistent configuration load incomplete: %d", ret);

        return ret;
    }

    if (ctx.restored_count == 0) {
        LOG_INF("No persistent configurations restored");
    } else {
        LOG_INF("Persistent configurations loaded: %zu", ctx.restored_count);
    }

    return 0;
}

/**
 * @brief Save a service configuration to persistent storage.
 *
 * Stores the complete service JSON under its corresponding
 * Settings key using the NVS backend.
 *
 * @param service Service configuration name.
 * @param json JSON configuration data.
 * @param length JSON data length excluding the null terminator.
 *
 * @return 0 on success, negative errno on failure.
 */
int config_storage_save(const char *service, const char *json, size_t length)
{
    char key[SETTINGS_FULL_NAME_LEN];
    int ret;

    if (!storage_ready) {
        return -EIO;
    }

    if (service == NULL || json == NULL || length == 0) {
        return -EINVAL;
    }

    /* Generate the complete Settings key */
    ret = snprintf(key, sizeof(key), "%s/%s", CONFIG_STORAGE_ROOT, service);

    if (ret < 0 || (size_t)ret >= sizeof(key)) {
        return -ENAMETOOLONG;
    }

    LOG_DBG("Saving configuration: %s", key);

    /* Save JSON data using the Settings backend */
    ret = settings_save_one(key, json, length);

    if (ret != 0) {
        LOG_ERR("Configuration save failed: %s (%d)", service, ret);
        return ret;
    }

    LOG_INF("Configuration saved: %s (%zu bytes)", service, length);

    return 0;
}