/*
 * Copyright (c) 2025 Netfeasa Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file modem_manager.c
 * @brief USB cellular modem initialization and pipe ownership.
 * @details One worker owns USB startup and modem pipe reopening.
 */

#include <errno.h>

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/logging/log.h>
#include <zephyr/modem/backend/uart.h>
#include <zephyr/modem/pipe.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/usb/usbh.h>

#include "modem_manager.h"

LOG_MODULE_REGISTER(modem_manager, CONFIG_APP_LOG_LEVEL);


#define MODEM_UART_NAME             "usbh_vs_0"
#define MODEM_UART_RX_SIZE          1024
#define MODEM_UART_TX_SIZE          128
#define MODEM_STACK_SIZE            3072
#define MODEM_PRIORITY              7
#define MODEM_RETRY_MS              500

/* Thread-only API provided by the USB Host Vendor Serial driver. */
extern int usbh_vs_wait_ready(const struct device *dev);

USBH_CONTROLLER_DEFINE(host_ctx,
                       DEVICE_DT_GET(DT_NODELABEL(zephyr_uhc0)));

static struct modem_backend_uart uart_backend;

static uint8_t modem_uart_rx_buf[MODEM_UART_RX_SIZE];
static uint8_t modem_uart_tx_buf[MODEM_UART_TX_SIZE];

/* Never hold this lock while waiting for USB or modem events. */
K_MUTEX_DEFINE(modem_session_lock);
static atomic_t started;
static struct k_thread modem_thread;

K_THREAD_STACK_DEFINE(modem_stack, MODEM_STACK_SIZE);

/** @brief Attach the persistent UART backend once, before the first open. */
static struct modem_pipe *init_modem_pipe(const struct device *dev)
{
    struct modem_pipe *pipe;

    const struct modem_backend_uart_config config = {
        .uart = dev,
        .receive_buf = modem_uart_rx_buf,
        .receive_buf_size = sizeof(modem_uart_rx_buf),
        .transmit_buf = modem_uart_tx_buf,
        .transmit_buf_size = sizeof(modem_uart_tx_buf),
    };

    pipe = modem_backend_uart_init(&uart_backend, &config);

    if (pipe == NULL) {
        return NULL;
    }

    at_client_attach(pipe);

    return pipe;
}

/** @brief Initialize the controller once. A modem unplug never resets the host. */
static void modem_worker(void *p1, void *p2, void *p3)
{
    const struct device *dev = device_get_binding(MODEM_UART_NAME);
    struct modem_pipe *pipe;
    int ret;

    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);

    if (dev == NULL || !device_is_ready(dev) || !device_is_ready(host_ctx.dev)) {
        LOG_ERR("USB controller or Vendor Serial device unavailable");
        goto failed;
    }

    pipe = init_modem_pipe(dev);
    if (pipe == NULL) {
        LOG_ERR("Modem UART backend initialization failed");
        goto failed;
    }

    ret = usbh_init(&host_ctx);
    if (ret < 0 && ret != -EALREADY) {
        LOG_ERR("USB Host init failed: %d", ret);
        goto failed;
    }

    while ((ret = usbh_enable(&host_ctx)) < 0 && ret != -EALREADY) {
        LOG_WRN("USB Host enable failed: %d", ret);
        k_sleep(K_MSEC(MODEM_RETRY_MS));
    }

    LOG_INF("Waiting for USB AT interface");
    for (;;) {
        ret = usbh_vs_wait_ready(dev);
        if (ret != 0) {
            k_sleep(K_MSEC(MODEM_RETRY_MS));
            continue;
        }

        /* The async UART backend publishes OPENED before open returns.
         * Serialize backend state reset with the previous session's TX.
         */
        k_mutex_lock(&modem_session_lock, K_FOREVER);
        ret = modem_pipe_open_async(pipe);
        k_mutex_unlock(&modem_session_lock);

        if (ret < 0 || !at_client_is_ready()) {
            if (ret < 0 && ret != -ENOTCONN) {
                LOG_WRN("Modem pipe open failed: %d", ret);
            }
            k_sleep(K_MSEC(MODEM_RETRY_MS));
            continue;
        }

        LOG_INF("Modem pipe opened");
        while (at_client_is_ready()) {
            at_client_process_rx();
        }
        LOG_INF("Modem pipe closed");
        /* RX can stop without physical removal. Bound retry frequency
         * even if the same endpoint repeatedly fails after opening.
         */
        k_sleep(K_MSEC(MODEM_RETRY_MS));
    }

failed:
    atomic_clear(&started);
}

int modem_manager_init(void)
{
    if (!atomic_cas(&started, 0, 1)) {
        return 0;
    }

    k_thread_create(&modem_thread, modem_stack,
                    K_THREAD_STACK_SIZEOF(modem_stack), modem_worker,
                    NULL, NULL, NULL, K_PRIO_PREEMPT(MODEM_PRIORITY),
                    0, K_NO_WAIT);
    (void)k_thread_name_set(&modem_thread, "modem");

    return 0;
}

bool modem_manager_is_ready(void)
{
    return at_client_is_ready();
}

int modem_manager_send_at(const char *command, at_client_rx_cb_t callback, void *user_data)
{
    int ret;

    if (k_mutex_lock(&modem_session_lock, K_NO_WAIT) != 0) {
        return -EBUSY;
    }
    ret = at_client_send(command, callback, user_data);
    k_mutex_unlock(&modem_session_lock);
    return ret;
}
