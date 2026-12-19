/* SPDX-License-Identifier: Apache-2.0 */

/**
 * @file modem_manager.h
 * @brief Cellular modem lifecycle and manual AT access.
 */

#ifndef APP_MODEM_MANAGER_H_
#define APP_MODEM_MANAGER_H_

#include "at_client.h"

/**
 * @brief Start the asynchronous modem initialization worker.
 * @return 0 if started or already started.
 * @note USB enumeration and pipe opening occur outside the main thread.
 */
int modem_manager_init(void);

/** @brief Return true when the AT pipe is open. */
bool modem_manager_is_ready(void);

/** @brief Current state of the automatic data session. */
const char *modem_manager_status(void);
bool modem_manager_ecm_active(void);
void modem_manager_refresh(void);

/** @brief Copy CID 1 DNS in network order. Return 1 if valid, 0 if absent or -EAGAIN if busy. */
int modem_manager_get_dns(uint32_t servers[2]);

/**
 * @brief Submit a manual AT command to the modem.
 * @return 0 when queued to the worker, negative errno otherwise.
 */
int modem_manager_send_at(const char *command, at_client_rx_cb_t callback,
                          void *user_data);

#endif /* APP_MODEM_MANAGER_H_ */
