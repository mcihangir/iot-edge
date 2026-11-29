/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file config_param_tables.h
 * @brief Service parameter tables.
 * @author Mehmet Cihangir
 * @date 2026-11-29
 */

#ifndef CONFIG_PARAM_TABLES_H
#define CONFIG_PARAM_TABLES_H
#include "config_types.h"
#include "config_param_descr.h"

static const struct config_param_descr tcp_client_params[] = {
    CONFIG_PARAM_BOOL(struct tcp_client_config, enabled),
    CONFIG_PARAM_STRING(struct tcp_client_config, host),
    CONFIG_PARAM_INT32(struct tcp_client_config, port),
    CONFIG_PARAM_INT32(struct tcp_client_config, connect_timeout_ms),
    CONFIG_PARAM_INT32(struct tcp_client_config, reconnect_interval_ms),
};

static const struct config_param_descr tcp_server_params[] = {
    CONFIG_PARAM_BOOL(struct tcp_server_config, enabled),
    CONFIG_PARAM_STRING(struct tcp_server_config, bind_address),
    CONFIG_PARAM_INT32(struct tcp_server_config, port),
    CONFIG_PARAM_INT32(struct tcp_server_config, max_clients),
};
#endif /* CONFIG_PARAM_TABLES_H */
