/* SPDX-License-Identifier: Apache-2.0 */
/** @file Startup failures must leave independent workers runnable. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdint.h>
typedef int k_timeout_t;
#define LOG_MODULE_REGISTER(...)
#define LOG_INF(...)
#define LOG_ERR(...)
static unsigned attempts, started;
static int config_init(void) {return 0;}
static int network_manager_init(void) {++attempts; return -ENOMEM;}
static int app_http_server_init(void) {return -EIO;}
static int pwm_led_init(void) {return -ENODEV;}
static void tcp_client_init(void) {started |= 1;}
static void app_io_init(void) {started |= 2;}
static void telemetry_init(void) {started |= 4;}
static void mqtt_service_init(void) {started |= 8;}
static int modem_manager_init(void) {started |= 16; return 0;}
#ifdef CONFIG_TASK_WDT
struct device;
static int task_wdt_init(const struct device *d) {assert(!d); return 0;}
#endif
#define main firmware_start
#include "main.c"
#undef main
int main(void)
{
    assert(!firmware_start() && started==31 && attempts==1);
    puts("PASS main returns after one request despite network scheduling, HTTP and PWM errors");
}
