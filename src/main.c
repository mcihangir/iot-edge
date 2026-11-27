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


int main(void)
{
    printk("IoT-Edge Application Started\n");

#ifdef CONFIG_APP_NETWORKING
    printk("Networking Enabled\n");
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
