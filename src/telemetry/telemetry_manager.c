/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file telemetry_manager.c
 * @brief Periodic telemetry scheduling and report management.
 * @author Mehmet Cihangir
 * @date 2026-12-04
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <stdint.h>
#include <stdio.h>
#include <errno.h>

#include "config_manager.h"
#include "telemetry_manager.h"
#include "app_zbus.h"
#include "gnss.h"
#include "temperature_sensor.h"
#include "app_io.h"
#include "network_manager.h"
#include "tcp_client.h"
#include "system_info.h"

LOG_MODULE_REGISTER(telemetry_manager, CONFIG_APP_LOG_LEVEL);

#define TELEMETRY_THREAD_STACK_SIZE  2048
#define TELEMETRY_THREAD_PRIORITY    7

/**
 * @brief Supported telemetry report types.
 */
enum telemetry_type {
    TELEMETRY_GNSS = 0,
    TELEMETRY_SENSORS,
    TELEMETRY_IO,
    TELEMETRY_SYSTEM,
    TELEMETRY_TYPE_COUNT
};

/**
 * @brief Telemetry report scheduling information.
 */
struct telemetry_schedule {
    int32_t interval_ms;
    int64_t next_due_ms;
};

/* Telemetry scheduling table */
static struct telemetry_schedule schedules[TELEMETRY_TYPE_COUNT];

/* Telemetry report names */
static const char *const telemetry_names[] = {
    [TELEMETRY_GNSS]    = "gnss",
    [TELEMETRY_SENSORS] = "sensors",
    [TELEMETRY_IO]      = "io",
    [TELEMETRY_SYSTEM]  = "system"
};

/**
 * @brief Build a telemetry JSON message.
 *
 * @param type Telemetry report type.
 * @param buffer Destination buffer.
 * @param size Destination buffer size.
 *
 * @return JSON message length or negative errno.
 */
static int telemetry_build_json(enum telemetry_type type,
                                char *buffer,
                                size_t size)
{
    int ret;

    switch (type) {

    case TELEMETRY_GNSS: {
        struct gnss_data gnss;

        ret = gnss_get_data(&gnss);

        if (ret < 0) {
            return ret;
        }

        return snprintf(buffer, size,
                        "{"
                        "\"type\":\"gnss\","
                        "\"latitude_e6\":%ld,"
                        "\"longitude_e6\":%ld,"
                        "\"altitude_mm\":%ld,"
                        "\"speed_mm_s\":%lu,"
                        "\"satellites\":%u,"
                        "\"fix\":%s,"
                        "\"simulated\":%s"
                        "}",
                        (long)gnss.latitude_e6,
                        (long)gnss.longitude_e6,
                        (long)gnss.altitude_mm,
                        (unsigned long)gnss.speed_mm_s,
                        (unsigned int)gnss.satellites,
                        gnss.fix ? "true" : "false",
                        gnss.simulated ? "true" : "false");
        }

    case TELEMETRY_SENSORS: {
        int32_t temperature_mc;

        ret = temperature_sensor_get_mc(&temperature_mc);
        if (ret < 0) {
            return ret;
        }

        return snprintf(buffer, size,
                        "{\"type\":\"sensors\",\"temperature_mc\":%ld}",
                        (long)temperature_mc);
    }

    case TELEMETRY_IO: {
        uint32_t io;

        ret = app_io_get(&io);
        if (ret < 0) {
            return ret;
        }

        return snprintf(buffer, size,
                        "{\"type\":\"io\",\"state\":%lu}",
                        (unsigned long)io);
    }

case TELEMETRY_SYSTEM: {
        const struct system_info *info = system_info_get();

        int network_state = -1;
        int tcp_state = -1;

    #if defined(CONFIG_APP_NETWORKING)
        network_state = network_manager_get_state();
    #endif

    #if defined(CONFIG_APP_TCP_CLIENT)
        tcp_state = tcp_client_get_state();
    #endif

        return snprintf(buffer, size,
                        "{"
                        "\"type\":\"system\","
                        "\"uptime_sec\":%llu,"
                        "\"app_version\":\"%s\","
                        "\"network_state\":%d,"
                        "\"tcp_state\":%d"
                        "}",
                        (unsigned long long)(k_uptime_get() / 1000),
                        info->app_version,
                        network_state,
                        tcp_state);
    }

    default:
        return -EINVAL;
    }
}

/**
 * @brief Build and publish a telemetry message.
 *
 * @param type Telemetry report type.
 */
static void telemetry_report(enum telemetry_type type)
{
    struct outbound_data_msg msg = {0};
    int ret;

    ret = telemetry_build_json(type,
                               msg.payload,
                               sizeof(msg.payload));

    if (ret < 0) {
        LOG_WRN("Telemetry %s build failed: %d",
                    telemetry_names[type], ret);
        return;
    }

    if ((size_t)ret >= sizeof(msg.payload)) {
        LOG_ERR("Telemetry message too large");
        return;
    }

    msg.len = (uint16_t)ret;

    ret = zbus_chan_pub(&outbound_data_chan,
                       &msg,
                       K_NO_WAIT);

    if (ret != 0) {
        LOG_ERR("Telemetry publish failed: %d", ret);
        return;
    }

    LOG_INF("Telemetry published: %s", msg.payload);
}

/**
 * @brief Update telemetry scheduling parameters.
 *
 * @param config Current telemetry configuration.
 */
static void telemetry_update_schedule(
    const struct telemetry_config *config)
{
    const int32_t intervals[] = {
        [TELEMETRY_GNSS]    = config->gnss_interval_ms,
        [TELEMETRY_SENSORS] = config->sensors_interval_ms,
        [TELEMETRY_IO]      = config->io_interval_ms,
        [TELEMETRY_SYSTEM]  = config->system_interval_ms
    };

    int64_t now = k_uptime_get();

    for (int i = 0; i < TELEMETRY_TYPE_COUNT; i++) {
        int32_t interval = config->enabled ? intervals[i] : 0;

        /* Keep unchanged schedules */
        if (schedules[i].interval_ms == interval) {
            continue;
        }

        schedules[i].interval_ms = interval;

        /* Zero interval disables periodic reporting */
        schedules[i].next_due_ms =
            interval > 0 ? now + interval : 0;

        LOG_DBG("%s interval: %d ms",
                telemetry_names[i], (int)interval);
    }
}

/**
 * @brief Process scheduled telemetry reports.
 *
 * @details Generate due reports and calculate the waiting
 *          time until the next scheduled report.
 *
 * @return Timeout until the next scheduled report.
 */
static k_timeout_t telemetry_process(void)
{
    int64_t next_due = INT64_MAX;

    for (int i = 0; i < TELEMETRY_TYPE_COUNT; i++) {
        struct telemetry_schedule *schedule = &schedules[i];

        /* Skip disabled reports */
        if (schedule->interval_ms <= 0) {
            continue;
        }

        int64_t now = k_uptime_get();

        if (now >= schedule->next_due_ms) {
            telemetry_report((enum telemetry_type)i);

            now = k_uptime_get();

            /* Advance to the next scheduled reporting time */
            schedule->next_due_ms +=
                ((now - schedule->next_due_ms) /
                 schedule->interval_ms + 1) *
                 schedule->interval_ms;
        }

        /* Find the nearest scheduled report */
        if (schedule->next_due_ms < next_due) {
            next_due = schedule->next_due_ms;
        }
    }

    /* Wait for configuration changes when all reports are disabled */
    if (next_due == INT64_MAX) {
        return K_FOREVER;
    }

    int64_t remaining_ms = next_due - k_uptime_get();

    return remaining_ms > 0 ?
           K_MSEC(remaining_ms) : K_NO_WAIT;
}

/**
 * @brief Telemetry thread entry function.
 *
 * @param p1 Unused.
 * @param p2 Unused.
 * @param p3 Unused.
 */
static void telemetry_thread(void *p1, void *p2, void *p3)
{
    struct telemetry_config config;
    k_timeout_t timeout;
    int ret;

    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);

    LOG_INF("Telemetry manager started");

    while (true) {
        /* Read current telemetry configuration */
        ret = config_get(CONFIG_TELEMETRY,
                         &config,
                         sizeof(config));

        if (ret < 0) {
            LOG_ERR("Telemetry configuration read failed: %d", ret);
            k_sleep(K_SECONDS(1));
            continue;
        }

        /* Apply configuration changes */
        telemetry_update_schedule(&config);

        /* Process scheduled telemetry reports */
        timeout = telemetry_process();

        /* Wait for the next report or configuration change */
#if defined(CONFIG_APP_CONFIG_RUNTIME)
        config_wait_changed(CONFIG_TELEMETRY, timeout);
#else
        k_sleep(timeout);
#endif
    }
}

/* Statically defined telemetry thread */
K_THREAD_DEFINE(telemetry_tid,
                TELEMETRY_THREAD_STACK_SIZE,
                telemetry_thread,
                NULL, NULL, NULL,
                TELEMETRY_THREAD_PRIORITY,
                0,
                SYS_FOREVER_MS);

/**
 * @brief Initialize the telemetry manager.
 *
 * @details Start the statically defined telemetry thread.
 */
void telemetry_init(void)
{
    k_thread_start(telemetry_tid);
}