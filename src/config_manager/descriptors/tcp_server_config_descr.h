/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file tcp_server_config_descr.h
 * @brief TCP server JSON configuration descriptors.
 * @author Mehmet Cihangir
 * @date 2026-11-28
 */

#ifndef TCP_SERVER_CONFIG_DESCR_H_
#define TCP_SERVER_CONFIG_DESCR_H_

#include <zephyr/data/json.h>
#include "config_types.h"

/**
 * @brief JSON descriptor table for TCP server configuration.
 */
static const struct json_obj_descr tcp_server_config_descr[] = {
    JSON_OBJ_DESCR_PRIM_NAMED(struct tcp_server_config,
                             "enabled",
                             enabled,
                             JSON_TOK_TRUE),

    JSON_OBJ_DESCR_PRIM_NAMED(struct tcp_server_config,
                             "bind_address",
                             bind_address,
                             JSON_TOK_STRING_BUF),

    JSON_OBJ_DESCR_PRIM_NAMED(struct tcp_server_config,
                             "port",
                             port,
                             JSON_TOK_NUMBER),

    JSON_OBJ_DESCR_PRIM_NAMED(struct tcp_server_config,
                             "max_clients",
                             max_clients,
                             JSON_TOK_NUMBER),
};

#endif /* TCP_SERVER_CONFIG_DESCR_H_ */