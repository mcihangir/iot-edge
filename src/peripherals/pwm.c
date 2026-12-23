/**
 * SPDX-License-Identifier: Apache-2.0
 * @file pwm.c
 * @brief Map a logical PWM channel to its Devicetree controller and period.
 * @author Mehmet Cihangir
 */
#include <errno.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/sys/util.h>
#include "pwm.h"

static const struct pwm_dt_spec channels_pwm[] = {
    PWM_DT_SPEC_GET(DT_ALIAS(pwm_out1)),
};

int pwm_set_duty(uint32_t channel, uint32_t percent)
{
    if (!channel || channel > ARRAY_SIZE(channels_pwm) || percent > 100U) {
        return -EINVAL;
    }
    const struct pwm_dt_spec *out = &channels_pwm[channel - 1];

    if (!pwm_is_ready_dt(out)) {
        return -ENODEV;
    }
    uint32_t pulse = (uint32_t)(((uint64_t)out->period * percent) / 100U);

    return pwm_set_pulse_dt(out, pulse);
}
