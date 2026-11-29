/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file tcp_client.c
 * @brief TCP client implementation.
 * @author Mehmet Cihangir
 * @date 2026-11-28
 */

#include <zephyr/kernel.h>
#include <zephyr/net/socket.h>
#include <zephyr/logging/log.h>
#include <errno.h>

#include "network_manager.h"
#include "tcp_client.h"

LOG_MODULE_REGISTER(tcp_client, CONFIG_APP_LOG_LEVEL);

#define TCP_THREAD_STACK_SIZE  2048
#define TCP_THREAD_PRIORITY    7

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

    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);

    LOG_INF("Waiting for network...");

    ret = network_manager_wait_ready(K_FOREVER);

    if (ret != 0) {
        LOG_ERR("Network wait failed: %d", ret);
        return;
    }

    LOG_INF("Network is ready");

    /* Create an IPv4 TCP socket */
    sock = zsock_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    if (sock < 0) {
        LOG_ERR("Socket creation failed: %d", errno);
        return;
    }

    LOG_DBG("Socket created: %d", sock);

    /* Configure remote server address */
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(80);

    ret = zsock_inet_pton(AF_INET,
                         "1.1.1.1",
                         &server_addr.sin_addr);

    if (ret != 1) {
        LOG_ERR("Invalid server IP address");
        zsock_close(sock);
        return;
    }

    LOG_DBG("Server address configured");

    /* Establish TCP connection */
    LOG_INF("Connecting to server...");

    ret = zsock_connect(sock,
                        (struct sockaddr *)&server_addr,
                        sizeof(server_addr));

    if (ret < 0) {
        LOG_ERR("Connection failed: %d", errno);
        zsock_close(sock);
        return;
    }

    LOG_INF("Connected to server");

    /* Release socket resources */
    zsock_close(sock);

    LOG_DBG("Socket closed");
}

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