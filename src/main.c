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
    printk("MC Blinky Application Started\n");

#ifdef CONFIG_APP_PWM_LED
    int ret = app_pwm_init();

    if (ret < 0) {
        printk("PWM initialization failed: %d\n", ret);
        return ret;
    }
#endif

    return 0;
}

//////////////////////////////////////////////////////////////////////////////////////////
//LED Blink Project
// /* 1000 msec = 1 sec */
// #define SLEEP_TIME_MS   50

// /* The devicetree node identifier for the "led0" alias. */
// #define LED0_NODE DT_ALIAS(led0)

// /*
//  * A build error on this line means your board is unsupported.
//  * See the sample documentation for information on how to fix this.
//  */
// static const struct gpio_dt_spec led = GPIO_DT_SPEC_GET(LED0_NODE, gpios);

// int main(void)
// {
// 	int ret;
// 	bool led_state = true;

// 	if (!gpio_is_ready_dt(&led)) {
// 		return 0;
// 	}

// 	ret = gpio_pin_configure_dt(&led, GPIO_OUTPUT_ACTIVE);
// 	if (ret < 0) {
// 		return 0;
// 	}

// 	while (1) {
// 		ret = gpio_pin_toggle_dt(&led);
// 		if (ret < 0) {
// 			return 0;
// 		}

// 		//led_state = !led_state;
// 		//printf("LED state: %s\n", led_state ? "ON" : "OFF");
// 		k_msleep(SLEEP_TIME_MS);
// 	}
// 	return 0;
// }