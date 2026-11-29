/**
 * Copyright (c) 2016 Intel Corporation
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file main.c
 * @brief IoT-Edge application entry point and module initialization.
 * @author Mehmet Cihangir
 * @date 2026-11-28
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#ifdef CONFIG_APP_PWM_LED
#include "pwm_led.h"
#endif

#ifdef CONFIG_APP_NETWORKING
#include "network_manager.h"
#endif

#ifdef CONFIG_APP_TCP_CLIENT
#include "tcp_client.h"
#endif

#ifdef CONFIG_APP_CONFIG_MANAGER
#include "config_manager.h"
#endif

#include "http_server.h"

LOG_MODULE_REGISTER(main, CONFIG_APP_LOG_LEVEL);

/**
 * @brief IoT-Edge application entry point.
 *
 * @details Initializes enabled application modules
 *          according to the Kconfig configuration.
 *
 * @return 0 on success, negative error code on failure.
 */
int main(void)
{
    LOG_INF("IoT-Edge application started");
    int ret; 

#ifdef CONFIG_APP_CONFIG_MANAGER
    int config_ret = config_manager_init();
    if (config_ret < 0) {
        LOG_ERR("Configuration Manager initialization failed: %d", config_ret);
        return config_ret;
    }
 #endif

#ifdef CONFIG_APP_NETWORKING
    network_manager_init();
#endif

#if defined(CONFIG_APP_HTTP_SERVER)
    app_http_server_init();
#endif

#ifdef CONFIG_APP_TCP_CLIENT
    tcp_client_init();
#endif

#ifdef CONFIG_APP_PWM_LED
    ret = pwm_led_init();
    if (ret < 0) {
        LOG_ERR("PWM LED initialization failed: %d", ret);
        return ret;
    }
#endif

    LOG_INF("Application initialization completed");

    return 0;
}