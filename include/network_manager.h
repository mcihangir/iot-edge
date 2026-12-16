/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file network_manager.h
 * @brief Public interface for network management.
 * @author Mehmet Cihangir
 * @date 2026-11-27
 */

#ifndef NETWORK_MANAGER_H_
#define NETWORK_MANAGER_H_

#include <zephyr/kernel.h>
#include <stdint.h>
#include "config_types.h"

/**
 * @brief Network connectivity states.
 */
enum network_state {
    NETWORK_STATE_DISCONNECTED = 0,
    NETWORK_STATE_CONNECTING,
    NETWORK_STATE_READY
};

/**
 * @brief Initialize the network manager.
 *
 * @return 0 on success, negative error code on failure.
 */
int network_manager_init(void);

/** @brief Schedule an interface rescan after a policy or modem change. */
void network_manager_refresh(void);

/** @brief Preserve an ECM session loss across a coalesced rescan. */
void network_manager_ecm_lost(void);

/** @brief Session identifier for rejecting stale DNS and socket results. */
uint32_t network_manager_generation(void);

/** @brief Begin a client attempt and discard wakeups from earlier attempts.
 * Pair every attempt with network_manager_end_attempt() after socket cleanup.
 * Check the service configuration event and route generation immediately after this call.
 */
uint32_t network_manager_begin_attempt(enum config_id client);

/** @brief Set zero linger on stale TCP sockets. The caller still owns close. */
void network_manager_prepare_tcp_close(int fd, uint32_t previous);

/** @brief Release the caller's route after closing its socket or canceling setup. */
void network_manager_end_attempt(enum config_id client);

/** @brief Wait for a route transition or retry deadline. */
void network_manager_wait_change(enum config_id client, uint32_t generation, k_timeout_t timeout);

/** @brief Interrupt the selected client's reconnect delay on a config write. */
void network_manager_client_changed(enum config_id client);

/**
 * @brief Get the current network state.
 *
 * @return Current network connectivity state.
 */
enum network_state network_manager_get_state(void);

/**
 * @brief Wait until the network is ready.
 *
 * @param timeout Maximum waiting time.
 *
 * @return 0 on success, negative error code on failure.
 */
int network_manager_wait_ready(k_timeout_t timeout);

#endif /* NETWORK_MANAGER_H_ */