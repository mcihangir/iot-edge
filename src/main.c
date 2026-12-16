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

#include "config_manager.h"
#include "telemetry_manager.h"
#include "app_io.h"

#if defined(CONFIG_APP_PWM_LED)
#include "pwm_led.h"
#endif

#if defined(CONFIG_APP_NETWORKING)
#include "network_manager.h"
#endif

#if defined(CONFIG_APP_TCP_CLIENT)
#include "tcp_client.h"
#endif

#if defined(CONFIG_APP_HTTP_SERVER)
#include "http_server.h"
#endif

#if defined(CONFIG_APP_MQTT_CLIENT)
#include "mqtt_client.h"
#endif

#if defined(CONFIG_APP_MODEM_MANAGER)
#include "modem_manager.h"
#endif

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

    LOG_INF("IoT-Edge application started");

    ret = config_init();
    if (ret < 0) {
        LOG_ERR("Configuration initialization failed: %d", ret);
        return ret;
    }

#if defined(CONFIG_APP_NETWORKING)
    network_manager_init();
#endif

#if defined(CONFIG_APP_HTTP_SERVER)
    ret = app_http_server_init();
    if (ret < 0) {
        LOG_ERR("HTTP Server initialization failed: %d", ret);
        return ret;
    }
#endif

#if defined(CONFIG_APP_TCP_CLIENT)
    tcp_client_init();
#endif

#if defined(CONFIG_APP_PWM_LED)
    ret = pwm_led_init();
    if (ret < 0) {
        LOG_ERR("PWM LED initialization failed: %d", ret);
        return ret;
    }
#endif

    app_io_init();

    telemetry_init();

 #if defined(CONFIG_APP_MQTT_CLIENT)
    mqtt_service_init();
#endif

#if defined(CONFIG_APP_MODEM_MANAGER)
    ret = modem_manager_init();
    if (ret < 0) {
        LOG_ERR("Modem Manager initialization failed: %d", ret);
    }
#endif

    LOG_INF("Application initialization completed");

    return 0;
}
