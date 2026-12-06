
/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file tcp_client.h
 * @brief TCP client public interface.
 * @author Mehmet Cihangir
 * @date 2026-11-30
 */

#ifndef TCP_CLIENT_H
#define TCP_CLIENT_H

enum tcp_client_state {
    TCP_CLIENT_STATE_IDLE = 0,
    TCP_CLIENT_STATE_WAITING_NETWORK,
    TCP_CLIENT_STATE_CONNECTING,
    TCP_CLIENT_STATE_CONNECTED,
    TCP_CLIENT_STATE_DISCONNECTED,
    TCP_CLIENT_STATE_ERROR,
};

/**
 * @brief Initialize the TCP client module.
 */
void tcp_client_init(void);

/**
 * @brief Get the current TCP client state.
 *
 * @return Current TCP client state.
 */
enum tcp_client_state tcp_client_get_state(void);

#endif /* TCP_CLIENT_H */
