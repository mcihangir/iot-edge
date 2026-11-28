/*
 * Copyright (c) 2016 Intel Corporation
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdio.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#ifdef CONFIG_APP_PWM_LED
#include "app_pwm.h"
#endif
#ifdef CONFIG_APP_NETWORKING
#include "network_manager.h"
#endif


int main(void)
{
    printk("IoT-Edge Application Started\n");

#ifdef CONFIG_APP_NETWORKING
    network_manager_init();
#endif

#ifdef CONFIG_APP_PWM_LED
    int ret = app_pwm_init();

    if (ret < 0) {
        printk("PWM initialization failed: %d\n", ret);
        return ret;
    }
#endif

    return 0;
}

#ifdef CONFIG_APP_NETWORKING

/**
 * @brief Test network readiness synchronization.
 *
 * @param p1 Pointer to the thread name.
 * @param p2 Unused.
 * @param p3 Unused.
 */
static void network_test_thread(void *p1, void *p2, void *p3)
{
    const char *name = p1;
    int ret;

    ARG_UNUSED(p2);
    ARG_UNUSED(p3);

    printk("[%s] Waiting for network...\n", name);

    ret = network_manager_wait_ready(K_FOREVER);

    if (ret == 0) {
        printk("[%s] Network is ready!\n", name);
    } else {
        printk("[%s] Wait failed: %d\n", name, ret);
    }
}

K_THREAD_DEFINE(network_test1_tid, 1024,
                network_test_thread,
                "TEST1", NULL, NULL,
                6, 0, 0);

K_THREAD_DEFINE(network_test2_tid, 1024,
                network_test_thread,
                "TEST2", NULL, NULL,
                5, 0, 0);

K_THREAD_DEFINE(network_test3_tid, 1024,
                network_test_thread,
                "TEST3", NULL, NULL,
                7, 0, 0);

#endif