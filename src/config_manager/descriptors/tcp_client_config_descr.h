/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file tcp_client_config_descr.h
 * @brief TCP client JSON configuration descriptors.
 * @author Mehmet Cihangir
 * @date 2026-11-28
 */

#ifndef TCP_CLIENT_CONFIG_DESCR_H_
#define TCP_CLIENT_CONFIG_DESCR_H_

#include <zephyr/data/json.h>
#include "config_types.h"

/**
 * @brief JSON descriptor table for TCP client configuration.
 */
static const struct json_obj_descr tcp_client_config_descr[] = {
    JSON_OBJ_DESCR_PRIM_NAMED(struct tcp_client_config,
                             "enabled",
                             enabled,
                             JSON_TOK_TRUE),

    JSON_OBJ_DESCR_PRIM_NAMED(struct tcp_client_config,
                             "host",
                             host,
                             JSON_TOK_STRING_BUF),

    JSON_OBJ_DESCR_PRIM_NAMED(struct tcp_client_config,
                             "port",
                             port,
                             JSON_TOK_NUMBER),

    JSON_OBJ_DESCR_PRIM_NAMED(struct tcp_client_config,
                             "connect_timeout_ms",
                             connect_timeout_ms,
                             JSON_TOK_NUMBER),

    JSON_OBJ_DESCR_PRIM_NAMED(struct tcp_client_config,
                             "reconnect_interval_ms",
                             reconnect_interval_ms,
                             JSON_TOK_NUMBER),
};

#endif /* TCP_CLIENT_CONFIG_DESCR_H_ */