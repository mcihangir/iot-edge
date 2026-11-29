/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file config_descriptors.h
 * @brief Root application JSON descriptor table.
 * @author Mehmet Cihangir
 * @date 2026-11-28
 */

#ifndef CONFIG_DESCRIPTORS_H_
#define CONFIG_DESCRIPTORS_H_

#include <zephyr/data/json.h>

#include "config_types.h"
#include "tcp_client_config_descr.h"
#include "tcp_server_config_descr.h"

/**
 * @brief Root application JSON descriptor table.
 */
static const struct json_obj_descr app_config_descr[] = {
    JSON_OBJ_DESCR_PRIM_NAMED(struct app_config,
                             "config_version",
                             config_version,
                             JSON_TOK_NUMBER),

    JSON_OBJ_DESCR_OBJECT_NAMED(struct app_config,
                               "tcp_client",
                               tcp_client,
                               tcp_client_config_descr),

    JSON_OBJ_DESCR_OBJECT_NAMED(struct app_config,
                               "tcp_server",
                               tcp_server,
                               tcp_server_config_descr),
};

#endif /* CONFIG_DESCRIPTORS_H_ */