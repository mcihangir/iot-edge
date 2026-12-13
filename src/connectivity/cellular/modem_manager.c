/*
 * Copyright (c) 2025 Netfeasa Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file modem_manager.c
 * @brief USB cellular modem initialization and pipe ownership.
 * @details Initial integration of the tested USB Vendor Serial backend.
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
#define MODEM_RECONNECT_INTERVAL_MS 1000
#define MODEM_RECOVERY_INTERVAL_MS   500


enum modem_state {
    MODEM_STATE_INIT,
    MODEM_STATE_WAIT_CONNECTION,
    MODEM_STATE_READY,
    MODEM_STATE_ERROR
};

USBH_CONTROLLER_DEFINE(host_ctx,
                       DEVICE_DT_GET(DT_NODELABEL(zephyr_uhc0)));

static struct modem_backend_uart uart_backend;

static uint8_t modem_uart_rx_buf[MODEM_UART_RX_SIZE];
static uint8_t modem_uart_tx_buf[MODEM_UART_TX_SIZE];

static atomic_t started;
static struct k_thread modem_thread;

K_THREAD_STACK_DEFINE(modem_stack, MODEM_STACK_SIZE);

/** @brief Initialize the UART backend and open its modem pipe. */
static struct modem_pipe *init_modem_pipe(
    const struct device *dev)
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

/** @brief Initialize USB Host and process AT receive events. */
static void modem_worker(void *p1, void *p2, void *p3)
{
    const struct device *dev;
    struct modem_pipe *pipe = NULL;
    enum modem_state state = MODEM_STATE_INIT;
    int ret;

    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);

    LOG_INF("Cellular modem manager started");

    while (true) {

        switch (state) {

        case MODEM_STATE_INIT:

            dev = device_get_binding(MODEM_UART_NAME);

            if (dev == NULL || !device_is_ready(dev)) {
                LOG_ERR("USB Vendor Serial device not ready");
                state = MODEM_STATE_ERROR;
                break;
            }

            ret = usbh_init(&host_ctx);

            if (ret < 0) {
                LOG_ERR("USB Host init failed: %d", ret);
                state = MODEM_STATE_ERROR;
                break;
            }

            ret = usbh_enable(&host_ctx);

            if (ret < 0) {
                LOG_ERR("USB Host enable failed: %d", ret);
                state = MODEM_STATE_ERROR;
                break;
            }

            pipe = init_modem_pipe(dev);

            if (pipe == NULL) {
                LOG_ERR("Modem pipe initialization failed");
                state = MODEM_STATE_ERROR;
                break;
            }

            LOG_INF("Waiting for modem connection");

            state = MODEM_STATE_WAIT_CONNECTION;
            break;


        case MODEM_STATE_WAIT_CONNECTION:

            ret = modem_pipe_open_async(pipe);

            if (ret < 0 && ret != -ENOTCONN) {
                LOG_WRN("Modem pipe open failed: %d", ret);
            }

            if (at_client_is_ready()) {
                LOG_INF("Modem pipe opened");

                state = MODEM_STATE_READY;
                break;
            }

            k_sleep(K_MSEC(MODEM_RECONNECT_INTERVAL_MS));
            break;


        case MODEM_STATE_READY:

            if (at_client_is_ready()) {
                at_client_process_rx();
            }

            if (!at_client_is_ready()) {
                LOG_WRN("Modem disconnected");

                state = MODEM_STATE_WAIT_CONNECTION;
            }

            break;


        case MODEM_STATE_ERROR:

            LOG_WRN("Recovering modem manager");

            if (device_is_ready(host_ctx.dev)) {

                usbh_disable(&host_ctx);

                ret = usbh_shutdown(&host_ctx);

                if (ret < 0 && ret != -EALREADY) {
                    LOG_ERR("USB Host shutdown failed: %d", ret);

                    k_sleep(K_MSEC(MODEM_RECOVERY_INTERVAL_MS));
                    break;
                }
            }

            pipe = NULL;

            k_sleep(K_MSEC(MODEM_RECOVERY_INTERVAL_MS));

            state = MODEM_STATE_INIT;
            break;
        }
    }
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

    return 0;
}

bool modem_manager_is_ready(void)
{
    return at_client_is_ready();
}

int modem_manager_send_at(const char *command, at_client_rx_cb_t callback,
                          void *user_data)
{
    return at_client_send(command, callback, user_data);
}