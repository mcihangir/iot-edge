/**
 * SPDX-License-Identifier: Apache-2.0
 * @file pwm.h
 * @brief Logical PWM channels with board-defined periods.
 */
#ifndef IOT_EDGE_PWM_H
#define IOT_EDGE_PWM_H

#include <stdint.h>

/** @brief Set duty in whole percent from 0 through 100. Channels start at 1. */
int pwm_set_duty(uint32_t channel, uint32_t percent);

#endif
