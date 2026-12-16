/* SPDX-License-Identifier: Apache-2.0 */

/**
 * @file at_client.h
 * @brief Transport-independent manual AT command client.
 */

#ifndef APP_AT_CLIENT_H_
#define APP_AT_CLIENT_H_

#include <zephyr/kernel.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct modem_pipe;

/** @brief Receive callback, invoked in the modem worker thread. */
typedef void (*at_client_rx_cb_t)(const uint8_t *data, size_t len,
                                 void *user_data);

/** @brief Attach the client to a pipe before opening it. */
void at_client_attach(struct modem_pipe *pipe);

/** @brief Return true when the modem pipe is open. */
bool at_client_is_ready(void);

/**
 * @brief Submit a complete AT command with a trailing carriage return.
 * @param command Null-terminated command without CR/LF (max. 191 bytes).
 * @param callback Receive callback for subsequent modem data.
 * @param user_data Callback context, which must remain valid.
 * @return 0 if all bytes were accepted, negative errno otherwise.
 * @note Does not wait for a modem response. Send one command at a time.
 */
int at_client_send(const char *command, at_client_rx_cb_t callback,
                   void *user_data);

/** @brief Wait for an RX event and process available modem data. */
void at_client_process_rx(k_timeout_t timeout);

/** @brief Interrupt the worker wait for a request or configuration change. */
void at_client_wake(void);

#endif /* APP_AT_CLIENT_H_ */