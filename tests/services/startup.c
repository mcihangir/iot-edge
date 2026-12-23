/* SPDX-License-Identifier: Apache-2.0 */
/** @file Startup failures must leave independent workers runnable. */
#include <assert.h>
#include <stdbool.h>
#include <errno.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "system_info.h"
typedef int k_timeout_t;
#define LOG_MODULE_REGISTER(...)
static char first_log[96];
#define LOG_INF(...) do { if (!first_log[0]) snprintf(first_log, sizeof(first_log), __VA_ARGS__); } while (0)
#define LOG_ERR(...)
#define LOG_WRN(...)
static unsigned attempts, started;

const struct system_info *system_info_get(void)
{
    static const struct system_info info = { .app_version = "7.8.9-rc1" };
    return &info;
}

static int config_init(void) {return 0;}
static int network_manager_init(void) {++attempts; return -ENOMEM;}
static int app_http_server_init(void) {return -EIO;}
static int io_init(void) {return -ENODEV;}
static void tcp_client_init(void) {started |= 1;}
static void board_demo_start(void) {started |= 2;}
static void telemetry_init(void) {started |= 4;}
static void mqtt_service_init(void) {started |= 8;}
static int modem_manager_init(void) {started |= 16; return 0;}
#ifdef CONFIG_TASK_WDT
struct device;
static int task_wdt_init(const struct device *d) {assert(!d); return 0;}
#endif
#define CONFIG_APP_MQTT_CLIENT 1
#define CONFIG_APP_DFU_MANAGER 1
static int startup_notifications;
void update_health_started(bool ok) { assert(!ok); startup_notifications++; }
#define main firmware_start
#include "main.c"
#undef main
int main(void)
{
    assert(!firmware_start() && started==31 && attempts==1 && startup_notifications==1);
    assert(strcmp(first_log, "IoT-Edge v7.8.9-rc1 application started") == 0);
    puts("PASS startup reports the application version from system info");
    puts("PASS main returns after one request despite network scheduling, HTTP and digital I/O errors");
}
