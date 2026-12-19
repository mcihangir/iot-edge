/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file tcp_client.c
 * @brief Persistent TCP client service.
 * @author Mehmet Cihangir
 * @date 2026-12-06
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/socket.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/fdtable.h>
#include <zephyr/sys/util.h>

#include "tcp_client.h"
#include "config_manager.h"
#include "network_manager.h"
#include "app_zbus.h"

LOG_MODULE_REGISTER(tcp_client, CONFIG_APP_LOG_LEVEL);

#include "service_session.h"

#define TCP_THREAD_STACK_SIZE  3072
#define TCP_THREAD_PRIORITY    7
#define TCP_POLL_TIMEOUT_MS    500
#define TCP_SEND_TIMEOUT_MS    5000
#define TCP_RX_BUFFER_SIZE     256
#define TCP_MIN_SLEEP_MS       10

#define TCP_POLL_ERRORS (ZSOCK_POLLERR | ZSOCK_POLLHUP | ZSOCK_POLLNVAL)

/**
 * @brief TCP session state owned by the TCP client thread.
 */
struct tcp_session {
    int sock;
    char tx_data[OUTBOUND_DATA_MAX_SIZE + 1];
    size_t tx_len;
    size_t tx_offset;
    int64_t tx_deadline;
};

static atomic_t current_state = ATOMIC_INIT(TCP_CLIENT_STATE_IDLE);

ZBUS_MSG_SUBSCRIBER_DEFINE_WITH_ENABLE(tcp_subscriber, false);
ZBUS_CHAN_ADD_OBS(outbound_data_chan, tcp_subscriber, 0);

/**
 * @brief Discard pending outbound messages and release Zbus buffers.
 *
 * @note The TCP subscriber must be disabled before flushing.
 */
static void client_flush(void)
{
    struct outbound_data_msg msg;
    const struct zbus_channel *chan;

    while (zbus_sub_wait_msg(&tcp_subscriber, &chan, &msg,
                             K_NO_WAIT) == 0) {
    }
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
 * @brief Wait for a TCP configuration change or a timeout.
 *
 * @param timeout Maximum waiting time or K_FOREVER.
 *
 * @note Without runtime configuration support, the thread sleeps for the
 *       specified timeout instead.
 */
static void client_wait(k_timeout_t timeout)
{
#if defined(CONFIG_APP_CONFIG_RUNTIME)
    config_wait_changed(CONFIG_TCP_CLIENT, timeout);
#else
    k_sleep(timeout);
#endif
}

static uint32_t session_generation;

/**
 * @brief Check whether the TCP session can continue.
 *
 * @return 0 if the session can continue, -ECANCELED on configuration change,
 *         or -ENETDOWN if the network is not ready.
 */
static int client_check(void)
{
#if defined(CONFIG_APP_CONFIG_RUNTIME)
    if (config_wait_changed(CONFIG_TCP_CLIENT, K_NO_WAIT)) {
        return -ECANCELED;
    }
#endif
    if (network_manager_get_state() != NETWORK_STATE_READY || session_generation != network_manager_generation()) {
        return -ENETDOWN;
    }

    return 0;
}

/**
 * @brief Create and connect a non-blocking IPv4 TCP socket.
 *
 * @param session TCP session context.
 * @param config TCP client configuration.
 *
 * @return 0 on success, negative errno on failure.
 *
 * @note The caller is responsible for socket cleanup on all exit paths.
 * @note Zephyr 4.3.0: check fix #106817 for cancellation of pending handshakes.
 */
static int client_connect(struct tcp_session *session,
                          const struct tcp_client_config *config)
{
    struct sockaddr_in server = {
        .sin_family = AF_INET,
        .sin_port = htons((uint16_t)config->port),
    };
    if (config->port < 1 || config->port > 65535 ||
        config->connect_timeout_ms <= 0 ||
        zsock_inet_pton(AF_INET, config->host, &server.sin_addr) != 1) {
        return -EINVAL;
    }

    session->sock = zsock_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (session->sock < 0) {
        return -errno;
    }
    if (zsock_fcntl(session->sock, ZVFS_F_SETFL, ZVFS_O_NONBLOCK) < 0) {
        return -errno;
    }

    int ret = client_check();
    if (ret < 0) {
        return ret;
    }

    int64_t deadline = k_uptime_get() + config->connect_timeout_ms;

    ret = zsock_connect(session->sock, (const struct sockaddr *)&server,
                        sizeof(server));
    if (ret == 0) {
        return k_uptime_get() >= deadline ? -ETIMEDOUT : client_check();
    }

    if (errno != EINPROGRESS && errno != EALREADY) {
        return -errno;
    }

    struct zsock_pollfd fds = {
        .fd = session->sock,
        .events = ZSOCK_POLLOUT,
    };

    while (true) {
        ret = client_check();
        if (ret < 0) {
            return ret;
        }

        int64_t remaining = deadline - k_uptime_get();
        if (remaining <= 0) {
            return -ETIMEDOUT;
        }

        int64_t started = k_uptime_get();
        fds.revents = 0;
        ret = zsock_poll(&fds, 1, (int)MIN(remaining, TCP_POLL_TIMEOUT_MS));
        if (ret < 0 && errno != EINTR) {
            return -errno;
        }

        if (ret > 0 && (fds.revents & (ZSOCK_POLLOUT | TCP_POLL_ERRORS))) {
            int error = 0;
            socklen_t len = sizeof(error);

            if (zsock_getsockopt(session->sock, SOL_SOCKET, SO_ERROR,
                                 &error, &len) < 0) {
                return -errno;
            }
            if (error != 0) {
                return error > 0 ? -error : error;
            }
            if (fds.revents & TCP_POLL_ERRORS) {
                return -ENOTCONN;
            }
            if (k_uptime_get() >= deadline) {
                return -ETIMEDOUT;
            }
            return client_check();
        }

        /* Normal poll timeout already yields the CPU. */
        if (k_uptime_get() - started < TCP_MIN_SLEEP_MS) {
            k_sleep(K_MSEC(TCP_MIN_SLEEP_MS));
        }
    }
}

/**
 * @brief Process one TCP session cycle, including Zbus, RX and TX events.
 *
 * @param session TCP session context.
 *
 * @return 0 to continue the session, negative errno on failure or cancellation.
 */
static int client_process(struct tcp_session *session)
{
    int ret = client_check();
    if (ret < 0) {
        return ret;
    }

    /* Fetch one message only when the previous frame is complete. */
    if (session->tx_len == 0) {
        struct outbound_data_msg msg;
        const struct zbus_channel *chan;

        ret = zbus_sub_wait_msg(&tcp_subscriber, &chan, &msg,
                                K_NO_WAIT);
        if (ret == 0) {
            if (msg.len > 0 && msg.len <= sizeof(msg.payload)) {
                memcpy(session->tx_data, msg.payload, msg.len);
                session->tx_data[msg.len] = '\n';
                session->tx_len = msg.len + 1U;
                session->tx_offset = 0;
                session->tx_deadline = k_uptime_get() + TCP_SEND_TIMEOUT_MS;
            } else {
                LOG_WRN("Invalid outbound message length");
            }
        } else if (ret != -ENOMSG) {
            return ret;
        }
    }

    struct zsock_pollfd fds = {
        .fd = session->sock,
        .events = ZSOCK_POLLIN,
    };
    int timeout = TCP_POLL_TIMEOUT_MS;

    if (session->tx_len != 0) {
        fds.events |= ZSOCK_POLLOUT;
        int64_t remaining = session->tx_deadline - k_uptime_get();
        if (remaining <= 0) {
            return -ETIMEDOUT;
        }
        timeout = (int)MIN(remaining, TCP_POLL_TIMEOUT_MS);
    }

    ret = zsock_poll(&fds, 1, timeout);
    if (ret < 0 && errno != EINTR) {
        return -errno;
    }

    short events = ret > 0 ? fds.revents : 0;

    ret = client_check();
    if (ret < 0) {
        return ret;
    }

    if (session->tx_len != 0 && k_uptime_get() >= session->tx_deadline) {
        return -ETIMEDOUT;
    }

    if (events & TCP_POLL_ERRORS) {
        int error = 0;
        socklen_t len = sizeof(error);

        if (zsock_getsockopt(session->sock, SOL_SOCKET, SO_ERROR,
                             &error, &len) == 0 && error != 0) {
            return error > 0 ? -error : error;
        }

        return -ENOTCONN;
    }

    if (events & ZSOCK_POLLIN) {
        char buffer[TCP_RX_BUFFER_SIZE];
        ssize_t received = zsock_recv(session->sock, buffer, sizeof(buffer),
                                      ZSOCK_MSG_DONTWAIT);
        if (received == 0) {
            return -ENOTCONN;
        }
        if (received < 0) {
            int error = errno;
            if (error != EAGAIN && error != EWOULDBLOCK && error != EINTR) {
                return -error;
            }
        }
        /* TODO: Feed received bytes to the inbound stream parser. */
    }

    if ((events & ZSOCK_POLLOUT) && session->tx_len != 0) {
        ssize_t sent = zsock_send(session->sock,
                                  session->tx_data + session->tx_offset,
                                  session->tx_len - session->tx_offset,
                                  ZSOCK_MSG_DONTWAIT);
        if (sent < 0) {
            int error = errno;
            /* ENOBUFS can be temporary in Zephyr's native TCP stack. */
            return (error == EAGAIN || error == EWOULDBLOCK ||
                    error == EINTR || error == ENOBUFS) ? 0 : -error;
        }
        if (sent == 0) {
            return -ENOTCONN;
        }
        session->tx_offset += (size_t)sent;
        if (session->tx_offset == session->tx_len) {
            LOG_DBG("TCP queued: %u bytes", (unsigned int)session->tx_len);
            session->tx_len = 0;
        }
    }

    return 0;
}

/**
 * @brief Disable the TCP subscriber and release session resources.
 *
 * @param session TCP session context.
 */
static void client_disconnect(struct tcp_session *session)
{
    /* Disable first, then release pending Zbus buffers. */
    int ret = zbus_obs_set_enable(&tcp_subscriber, false);
    if (ret < 0) {
        LOG_WRN("TCP subscriber disable failed: %d", ret);
    }

    client_flush();
    session->tx_len = 0;

    /* Serialize with a publication that may already be in progress.
     * Never hold the channel during socket operations.
     */
    ret = zbus_chan_claim(&outbound_data_chan, K_MSEC(TCP_POLL_TIMEOUT_MS));
    if (ret == 0) {
        client_flush();
        zbus_chan_finish(&outbound_data_chan);
    } else {
        LOG_WRN("TCP subscriber cleanup deferred: %d", ret);
    }

    if (session->sock >= 0) {
        service_prepare_close(session->sock, session_generation);
        if (zsock_close(session->sock) < 0) {
            LOG_WRN("TCP close failed: %d", errno);
        }
        session->sock = -1;
    }
}

/**
 * @brief Manage the TCP client connection, data transfer and reconnection.
 *
 * @param p1 Unused thread argument.
 * @param p2 Unused thread argument.
 * @param p3 Unused thread argument.
 */
static void tcp_client_thread(void *p1, void *p2, void *p3)
{
    struct tcp_client_config config;
    int ret;
    int32_t retry_ms = 0;

    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);

    LOG_INF("TCP client started");

    while (true) {
        struct tcp_session session = { .sock = -1 };

        /* Pace even repeated configuration or network changes. */
        k_sleep(K_MSEC(TCP_MIN_SLEEP_MS));

#if defined(CONFIG_APP_CONFIG_RUNTIME)
        /* Clear stale event BEFORE reading the configuration snapshot. */
        config_wait_changed(CONFIG_TCP_CLIENT, K_NO_WAIT);
#endif
        ret = config_get(CONFIG_TCP_CLIENT, &config, sizeof(config));
        if (ret < 0) {
            atomic_set(&current_state, TCP_CLIENT_STATE_ERROR);
            LOG_ERR("TCP configuration read failed: %d", ret);
            client_wait(K_SECONDS(1));
            continue;
        }

        if (!config.enabled) {
            atomic_set(&current_state, TCP_CLIENT_STATE_IDLE);
            LOG_INF("TCP client disabled");
            client_wait(K_FOREVER);
            continue;
        }

        atomic_set(&current_state, TCP_CLIENT_STATE_WAITING_NETWORK);
        ret = network_manager_wait_ready(K_MSEC(TCP_POLL_TIMEOUT_MS));
        if (ret != 0) {
            continue;
        }
        session_generation = network_manager_route_acquire();
        if (client_check() < 0) {
            network_manager_route_release();
            retry_ms = 0;
            continue;
        }

        atomic_set(&current_state, TCP_CLIENT_STATE_CONNECTING);
        LOG_INF("Connecting to %s:%d", config.host, (int)config.port);

        int watch = progress_start();
        ret = client_connect(&session, &config);

        if (ret == 0) {
            service_keepalive(session.sock);
            /* Flush and enable under the channel lock so a publication
             * from the previous session cannot race with activation.
             */
            ret = zbus_chan_claim(&outbound_data_chan,
                                  K_MSEC(TCP_POLL_TIMEOUT_MS));
            if (ret == 0) {
                client_flush();
                ret = zbus_obs_set_enable(&tcp_subscriber, true);
                zbus_chan_finish(&outbound_data_chan);
            }
        }

        if (ret == 0) {
            atomic_set(&current_state, TCP_CLIENT_STATE_CONNECTED);
            LOG_INF("TCP connected");
            int64_t connected_at = k_uptime_get();

            /* Active session, analogous to MQTT's inner loop. */
            while (ret == 0) {
                int64_t started = k_uptime_get();

                progress_feed(watch);
                ret = client_process(&session);

                /* Pace only fast cycles (RX flood, writable socket, EINTR). */
                if (ret == 0 &&
                    k_uptime_get() - started < TCP_MIN_SLEEP_MS) {
                    k_sleep(K_MSEC(TCP_MIN_SLEEP_MS));
                }
            }

            if (k_uptime_get() - connected_at >= 30000) {
                retry_ms = 0;
            }
            atomic_set(&current_state, TCP_CLIENT_STATE_DISCONNECTED);
        } else {
            atomic_set(&current_state, TCP_CLIENT_STATE_ERROR);
        }

        /* One cleanup path for every socket, including failed prepare. */
        client_disconnect(&session);
        progress_stop(watch);
        network_manager_route_release();

        if (ret == -ECANCELED) {
            retry_ms = 0;
            LOG_INF("TCP configuration changed");
            continue;
        }
        if (ret == -ENETDOWN) {
            retry_ms = 0;
            atomic_set(&current_state, TCP_CLIENT_STATE_WAITING_NETWORK);
            LOG_INF("TCP network unavailable");
            continue;
        }

        LOG_WRN("TCP ended: %d", ret);
        service_retry(CONFIG_TCP_CLIENT, session_generation, config.reconnect_interval_ms, &retry_ms);
    }
}

K_THREAD_DEFINE(tcp_client_tid,
                TCP_THREAD_STACK_SIZE,
                tcp_client_thread,
                NULL, NULL, NULL,
                TCP_THREAD_PRIORITY,
                0,
                SYS_FOREVER_MS);

/**
 * @brief Start the TCP client thread.
 */
void tcp_client_init(void)
{
    k_thread_start(tcp_client_tid);
}
