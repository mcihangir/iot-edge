/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file uart_service.c
 * @brief UART service and semaphore signaling demonstration.
 * @author Mehmet Cihangir
 * @date 2026-11-28
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(uart_service, CONFIG_APP_LOG_LEVEL);

#define UART_NODE               DT_CHOSEN(zephyr_console)

#define UART_THREAD_STACK       1024
#define UART_THREAD_PRIORITY    5
#define UART_UPDATE_MS          1000

/* External semaphore */
extern struct k_sem led_sem;

/* Function prototype */
static void uart_thread(void *p1,
                        void *p2,
                        void *p3);

/* Thread definition */
K_THREAD_DEFINE(uart_tid,
                UART_THREAD_STACK,
                uart_thread,
                NULL, NULL, NULL,
                UART_THREAD_PRIORITY,
                0,
                0);

/**
 * @brief UART service thread entry function.
 *
 * @details Validates the UART device and periodically
 *          signals the GPIO LED thread through a semaphore.
 *
 * @param p1 Unused.
 * @param p2 Unused.
 * @param p3 Unused.
 */
static void uart_thread(void *p1,
                        void *p2,
                        void *p3)
{
    const struct device *uart = DEVICE_DT_GET(UART_NODE);

    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);

    if (!device_is_ready(uart)) {
        LOG_ERR("UART device is not ready");
        return;
    }

    LOG_DBG("UART device: %s", uart->name);
    LOG_DBG("Update interval: %d ms", UART_UPDATE_MS);

    LOG_INF("UART service initialized");

    while (1) {

        k_sem_give(&led_sem);

        k_msleep(UART_UPDATE_MS);
    }
}