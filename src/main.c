/**
 * Copyright (c) 2016 Intel Corporation
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file main.c
 * @brief IoT-Edge application entry point and module initialization.
 * @author Mehmet Cihangir
 * @date 2026-12-04
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#if defined(CONFIG_TASK_WDT)
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/task_wdt/task_wdt.h>
#endif
#include "system_info.h"
#include "config_manager.h"
#include "telemetry_manager.h"
#include "app_io.h"
#include "pwm_led.h"
#include "network_manager.h"
#include "tcp_client.h"
#include "http_server.h"
#include "mqtt_client.h"
#include "modem_manager.h"

LOG_MODULE_REGISTER(main, CONFIG_APP_LOG_LEVEL);

/**
 * @brief IoT-Edge application entry point.
 *
 * @details Initializes the configuration manager and enabled
 *          application modules according to the Kconfig configuration.
 *
 * @return 0 on success, negative error code on failure.
 */
int main(void)
{
    int ret;

    LOG_INF("IoT-Edge v%s application started", system_info_get()->app_version);

    ret = config_init();
    if (ret < 0) {
        LOG_ERR("Configuration initialization failed: %d", ret);
        return ret;
    }

#if defined(CONFIG_TASK_WDT)
    const struct device *fallback = NULL;

#if defined(CONFIG_TASK_WDT_HW_FALLBACK)
    fallback = DEVICE_DT_GET(DT_ALIAS(watchdog0));
#endif
    ret = task_wdt_init(fallback);
    if (ret < 0) {
        LOG_ERR("Progress watch initialization failed: %d", ret);
        return ret;
    }
#endif

    ret = network_manager_init();
    if (ret < 0) {
        LOG_ERR("Network Manager scheduling failed: %d", ret);
    }

    ret = app_http_server_init();
    if (ret < 0) {
        LOG_ERR("HTTP Server initialization failed: %d", ret);
    }

    tcp_client_init();

    ret = pwm_led_init();
    if (ret < 0) {
        LOG_ERR("PWM LED initialization failed: %d", ret);
    }

    app_io_init();

    telemetry_init();

    mqtt_service_init();

    ret = modem_manager_init();
    if (ret < 0) {
        LOG_ERR("Modem Manager initialization failed: %d", ret);
    }

    LOG_INF("Application initialization completed");

    return 0;
}
