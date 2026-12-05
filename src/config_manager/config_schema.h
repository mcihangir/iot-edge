/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file config_schema.h
 * @brief Internal configuration service descriptor.
 * @author Mehmet Cihangir
 * @date 2026-12-04
 */

#ifndef CONFIG_SCHEMA_H
#define CONFIG_SCHEMA_H

#include <stddef.h>
#include <zephyr/data/json.h>

#include "config_types.h"

/**
 * @brief Configuration service descriptor.
 */
struct config_service {
    enum config_id id;
    const char *name;
    size_t offset;
    size_t size;
    const struct json_obj_descr *fields;
    size_t field_count;
};

#endif /* CONFIG_SCHEMA_H */