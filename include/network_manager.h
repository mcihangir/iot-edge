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


/**
 * @brief Network connectivity states.
 */
enum network_state {
    NETWORK_STATE_DISCONNECTED = 0,
    NETWORK_STATE_CONNECTING,
    NETWORK_STATE_READY
};

/**
 * @brief Schedule asynchronous startup. Registration failures retry on the same work item.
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

/** @brief Pin the current route during use. Recheck READY and generation after pinning. */
uint32_t network_manager_route_acquire(void);

/** @brief Release once per acquire, including canceled setup. Planned moves wait at most 2 s. */
void network_manager_route_release(void);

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