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