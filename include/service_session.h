/* SPDX-License-Identifier: Apache-2.0 */
/** @file Shared, stateless socket and retry helpers for service workers. */
#ifndef APP_SERVICE_SESSION_H_
#define APP_SERVICE_SESSION_H_

#include <errno.h>
#include <zephyr/net/socket.h>
#include "progress_watch.h"
#include "network_manager.h"
#include "config_manager.h"

/** @brief Enable idle peer detection on connected sockets when supported. */
static inline void service_keepalive(int fd)
{
#if defined(CONFIG_NET_TCP_KEEPALIVE)
    const int idle = 60, interval = 15, probes = 3, on = 1;

    if (zsock_setsockopt(fd, IPPROTO_TCP, ZSOCK_TCP_KEEPIDLE, &idle, sizeof(idle)) < 0 ||
        zsock_setsockopt(fd, IPPROTO_TCP, ZSOCK_TCP_KEEPINTVL, &interval, sizeof(interval)) < 0 ||
        zsock_setsockopt(fd, IPPROTO_TCP, ZSOCK_TCP_KEEPCNT, &probes, sizeof(probes)) < 0 ||
        zsock_setsockopt(fd, ZSOCK_SOL_SOCKET, ZSOCK_SO_KEEPALIVE, &on, sizeof(on)) < 0) {
        LOG_WRN("TCP keepalive unavailable: %d", errno);
    }
#else
    ARG_UNUSED(fd);
#endif
}

/** @brief Request abortive close only for a stale generation. */
static inline void service_prepare_close(int fd, uint32_t previous)
{
    if (fd < 0 || previous == network_manager_generation()) {
        return;
    }

    /* A FIN may be retransmitted after DHCP removes the old gateway.
     * Discard queued bytes only for a session invalidated by a route change.
     */
    const struct net_linger option = { .l_onoff = 1, .l_linger = 0 };

    if (zsock_setsockopt(fd, ZSOCK_SOL_SOCKET, ZSOCK_SO_LINGER, &option, sizeof(option)) < 0) {
        LOG_WRN("Stale TCP socket will use normal close (errno %d)", errno);
    }
}

/** @brief Return this delay and advance the bounded backoff. Zero resets the sequence. */
static inline int32_t service_delay(int32_t base, int32_t *next)
{
    int32_t delay = *next ? *next : base;

    *next = delay >= 60000 ? delay : MIN(60000, delay * 2);
    return delay;
}

/** @brief Wake on a private config change or observe a new route within 500 ms. */
static inline void service_retry(enum config_id id, uint32_t previous, int32_t base, int32_t *next)
{
    int64_t deadline = k_uptime_get() + service_delay(base, next);

    while (previous == network_manager_generation() && network_manager_get_state() == NETWORK_STATE_READY) {
        int64_t left = deadline - k_uptime_get();

        if (left <= 0) {
            return;
        }
        k_timeout_t slice = K_MSEC(MIN(left, 500));
#if defined(CONFIG_APP_CONFIG_RUNTIME)
        if (config_wait_changed(id, slice)) {
            break;
        }
#else
        ARG_UNUSED(id);
        k_sleep(slice);
#endif
    }
    *next = 0;
}

#endif
