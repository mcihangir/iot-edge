/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file config_param_descr.h
 * @brief Runtime parameter descriptor definitions.
 * @author Mehmet Cihangir
 * @date 2026-11-29
 */

#ifndef CONFIG_PARAM_DESCR_H
#define CONFIG_PARAM_DESCR_H
#include <stddef.h>

enum config_param_type {
    CONFIG_PARAM_TYPE_BOOL,
    CONFIG_PARAM_TYPE_INT32,
    CONFIG_PARAM_TYPE_STRING
};

struct config_param_descr {
    const char *name;
    enum config_param_type type;
    size_t offset;
    size_t size;
};

#define CONFIG_PARAM_ENTRY(_struct, _field, _type) \
    { .name = #_field, .type = (_type), \
      .offset = offsetof(_struct, _field), \
      .size = sizeof(((_struct *)0)->_field) }
#define CONFIG_PARAM_BOOL(_struct, _field) \
    CONFIG_PARAM_ENTRY(_struct, _field, CONFIG_PARAM_TYPE_BOOL)
#define CONFIG_PARAM_INT32(_struct, _field) \
    CONFIG_PARAM_ENTRY(_struct, _field, CONFIG_PARAM_TYPE_INT32)
#define CONFIG_PARAM_STRING(_struct, _field) \
    CONFIG_PARAM_ENTRY(_struct, _field, CONFIG_PARAM_TYPE_STRING)

#endif /* CONFIG_PARAM_DESCR_H */
