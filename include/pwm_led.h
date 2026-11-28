/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file pwm_led.h
 * @brief Public interface for PWM-based LED control.
 * @author Mehmet Cihangir
 * @date 2026-11-28
 */

#ifndef PWM_LED_H
#define PWM_LED_H

/**
 * @brief Initialize the PWM LED module.
 *
 * @return 0 on success, negative error code on failure.
 */
int pwm_led_init(void);

#endif /* PWM_LED_H */