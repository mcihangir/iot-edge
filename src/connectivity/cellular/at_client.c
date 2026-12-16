/*
 * Copyright (c) 2025 Netfeasa Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file at_client.c
 * @brief Asynchronous manual AT client using Zephyr Modem Pipe.
 * @details Adapted from the tested USB AT client. A complete command and
 *          its CR are submitted together to avoid single-byte transfers.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/modem/pipe.h>
#include <zephyr/sys/atomic.h>

#include "at_client.h"

LOG_MODULE_REGISTER(at_client, CONFIG_APP_LOG_LEVEL);

#define AT_TX_BUFFER_SIZE 192
#define AT_RX_BUFFER_SIZE 128

static struct modem_pipe *modem_pipe;
static atomic_t pipe_open;
static struct k_spinlock rx_lock;
static at_client_rx_cb_t rx_callback;
static void *rx_user_data;

K_SEM_DEFINE(rx_ready, 0, 1);
K_MUTEX_DEFINE(tx_lock);

/** @brief Signal pipe events without blocking or writing to the console. */
static void pipe_event_handler(struct modem_pipe *pipe, enum modem_pipe_event event, void *user_data)
{
    k_spinlock_key_t key;

    ARG_UNUSED(pipe);
    ARG_UNUSED(user_data);

    switch (event) {
    case MODEM_PIPE_EVENT_OPENED:
        atomic_set(&pipe_open, 1);
        break;
    case MODEM_PIPE_EVENT_RECEIVE_READY:
        k_sem_give(&rx_ready);
        break;
    case MODEM_PIPE_EVENT_CLOSED:
        key = k_spin_lock(&rx_lock);
        atomic_clear(&pipe_open);
        rx_callback = NULL;
        rx_user_data = NULL;
        k_spin_unlock(&rx_lock, key);
        k_sem_give(&rx_ready);
        break;
    default:
        break;
    }
}

void at_client_attach(struct modem_pipe *pipe)
{
    modem_pipe = pipe;
    atomic_clear(&pipe_open);
    modem_pipe_attach(pipe, pipe_event_handler, NULL);
}

bool at_client_is_ready(void)
{
    return atomic_get(&pipe_open) != 0;
}

int at_client_send(const char *command, at_client_rx_cb_t callback, void *user_data)
{
    uint8_t tx_buf[AT_TX_BUFFER_SIZE];
    size_t len;
    int ret;
    k_spinlock_key_t key;

    if (command == NULL || command[0] == '\0' ||
        strchr(command, '\r') != NULL || strchr(command, '\n') != NULL) {
        return -EINVAL;
    }

    len = strlen(command);
    if (len >= sizeof(tx_buf)) {
        return -EMSGSIZE;
    }

    if (!at_client_is_ready()) {
        return -ENOTCONN;
    }

    if (k_mutex_lock(&tx_lock, K_NO_WAIT) != 0) {
        return -EBUSY;
    }

    memcpy(tx_buf, command, len);
    tx_buf[len++] = '\r';

    /* RX snapshots the receiver under tx_lock. A rejected command must
     * not replace the callback for the previous successful submission.
     */
    if (!at_client_is_ready()) {
        k_mutex_unlock(&tx_lock);
        return -ENOTCONN;
    }
    ret = modem_pipe_transmit(modem_pipe, tx_buf, len);
    key = k_spin_lock(&rx_lock);
    if (!at_client_is_ready()) {
        ret = -ENOTCONN;
    } else if (ret == (int)len) {
        rx_callback = callback;
        rx_user_data = user_data;
    }
    k_spin_unlock(&rx_lock, key);
    k_mutex_unlock(&tx_lock);

    if (ret < 0) {
        return ret;
    }
    if (ret == 0) {
        return -EAGAIN;
    }
    if ((size_t)ret != len) {
        LOG_ERR("Incomplete AT TX: %d/%u bytes", ret, (unsigned int)len);
        /* Do not silently retry a partially submitted AT command. */
        return -EIO;
    }

    return 0;
}

void at_client_wake(void)
{
    k_sem_give(&rx_ready);
}

void at_client_process_rx(k_timeout_t timeout)
{
    uint8_t buf[AT_RX_BUFFER_SIZE];
    at_client_rx_cb_t callback;
    void *user_data;
    k_spinlock_key_t key;
    int ret;

    /* Wait for RX data or pipe closure. */
    k_sem_take(&rx_ready, timeout);

    /* Drain available RX data while the pipe is open. */
    for (int i = 0; i < 8 && at_client_is_ready(); i++) {

        ret = modem_pipe_receive(modem_pipe, buf, sizeof(buf));

        if (ret <= 0) {
            if (ret < 0) {
                LOG_WRN("Modem RX failed: %d", ret);
            }

            return;
        }

        k_mutex_lock(&tx_lock, K_FOREVER);
        key = k_spin_lock(&rx_lock);
        callback = rx_callback;
        user_data = rx_user_data;

        k_spin_unlock(&rx_lock, key);

        k_mutex_unlock(&tx_lock);

        if (callback != NULL && at_client_is_ready()) {
            callback(buf, (size_t)ret, user_data);
        }
    }
    at_client_wake();
}
