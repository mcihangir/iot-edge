/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file tcp_client.c
 * @brief TCP client implementation.
 * @author Mehmet Cihangir
 * @date 2026-12-04
 */

#include <zephyr/kernel.h>
#include <zephyr/net/socket.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>
#include <errno.h>

#include "config_manager.h"
#include "network_manager.h"
#include "tcp_client.h"

LOG_MODULE_REGISTER(tcp_client, CONFIG_APP_LOG_LEVEL);

#define TCP_THREAD_STACK_SIZE  2048
#define TCP_THREAD_PRIORITY    7

static atomic_t current_state = ATOMIC_INIT(TCP_CLIENT_STATE_IDLE);

/**
 * @brief Update the TCP client state.
 *
 * @param state New TCP client state.
 */
static void tcp_client_set_state(enum tcp_client_state state)
{
    atomic_set(&current_state, state);
}

/**
 * @brief Get the current TCP client state.
 *
 * @return Current TCP client state.
 */
enum tcp_client_state tcp_client_get_state(void)
{
    return (enum tcp_client_state)atomic_get(&current_state);
}

/**
 * @brief TCP client thread entry function.
 *
 * @param p1 Unused.
 * @param p2 Unused.
 * @param p3 Unused.
 */
static void tcp_client_thread(void *p1, void *p2, void *p3)
{
    int ret;
    int sock;
    struct sockaddr_in server_addr = {0};
    struct tcp_client_config config;

    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);

    /* Read TCP client configuration */
    ret = config_get(CONFIG_TCP_CLIENT, &config, sizeof(config));

    if (ret < 0) {
        tcp_client_set_state(TCP_CLIENT_STATE_ERROR);
        LOG_ERR("TCP client configuration read failed: %d", ret);
        return;
    }

    if (!config.enabled) {
        tcp_client_set_state(TCP_CLIENT_STATE_IDLE);
        LOG_INF("TCP client disabled");
        return;
    }

    /* Wait for network connectivity */
    tcp_client_set_state(TCP_CLIENT_STATE_WAITING_NETWORK);

    LOG_INF("Waiting for network...");

    ret = network_manager_wait_ready(K_FOREVER);

    if (ret != 0) {
        tcp_client_set_state(TCP_CLIENT_STATE_ERROR);
        LOG_ERR("Network wait failed: %d", ret);
        return;
    }

    LOG_INF("Network is ready");

    /* Create an IPv4 TCP socket */
    sock = zsock_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    if (sock < 0) {
        tcp_client_set_state(TCP_CLIENT_STATE_ERROR);
        LOG_ERR("Socket creation failed: %d", errno);
        return;
    }

    LOG_DBG("Socket created: %d", sock);

    /* Configure remote server address */
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons((uint16_t)config.port);

    ret = zsock_inet_pton(AF_INET, config.host, &server_addr.sin_addr);

    if (ret != 1) {
        LOG_ERR("Invalid server IP address");
        zsock_close(sock);
        tcp_client_set_state(TCP_CLIENT_STATE_ERROR);
        return;
    }

    LOG_DBG("Server address configured");

    /* Establish TCP connection */
    tcp_client_set_state(TCP_CLIENT_STATE_CONNECTING);

    LOG_INF("Connecting to %s:%d...", config.host, (int)config.port);

    ret = zsock_connect(sock, (struct sockaddr *)&server_addr, sizeof(server_addr));

    if (ret < 0) {
        LOG_ERR("Connection failed: %d", errno);
        zsock_close(sock);
        tcp_client_set_state(TCP_CLIENT_STATE_ERROR);
        return;
    }

    tcp_client_set_state(TCP_CLIENT_STATE_CONNECTED);

    LOG_INF("Connected to server");

    /* Release socket resources */
    ret = zsock_close(sock);

    if (ret < 0) {
        LOG_ERR("Socket close failed: %d", errno);
        tcp_client_set_state(TCP_CLIENT_STATE_ERROR);
        return;
    }

    tcp_client_set_state(TCP_CLIENT_STATE_DISCONNECTED);

    LOG_DBG("Socket closed");
}

/* Statically defined TCP client thread */
K_THREAD_DEFINE(tcp_client_tid,
                TCP_THREAD_STACK_SIZE,
                tcp_client_thread,
                NULL, NULL, NULL,
                TCP_THREAD_PRIORITY,
                0,
                SYS_FOREVER_MS);

/**
 * @brief Initialize the TCP client module.
 *
 * @details Start the statically defined TCP client thread.
 */
void tcp_client_init(void)
{
    k_thread_start(tcp_client_tid);
}