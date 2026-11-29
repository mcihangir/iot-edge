/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file config_shell.c
 * @brief Shell interface for runtime configuration.
 * @author Mehmet Cihangir
 * @date 2026-11-29
 */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/shell/shell.h>
#include <zephyr/sys/util.h>
#include "config_manager.h"
#include "config_param_tables.h"

/**
 * @brief Find a parameter by name.
 * @param table Parameter descriptor table.
 * @param count Number of entries.
 * @param name Parameter name.
 * @return Matching descriptor or NULL.
 */
static const struct config_param_descr *find_param(const struct config_param_descr *table, size_t count, const char *name)
{
    for (size_t i = 0; i < count; i++) {
        if (strcmp(table[i].name, name) == 0) {
            return &table[i];
        }
    }
    return NULL;
}

/**
 * @brief Parse a value into a local configuration snapshot.
 * @param config Snapshot to modify.
 * @param config_size Snapshot size in bytes.
 * @param param Parameter descriptor.
 * @param value Input string.
 * @return 0 on success, negative errno on failure.
 */
static int set_param(void *config, size_t config_size, const struct config_param_descr *param, const char *value)
{
    unsigned char *field;
    char *end;
    long number;
    int32_t integer;
    bool boolean;
    size_t len;

    if (param == NULL || param->offset > config_size || param->size > config_size - param->offset) {
        return -EINVAL;
    }
    field = (unsigned char *)config + param->offset;

    switch (param->type) {
    case CONFIG_PARAM_TYPE_BOOL:
        if (param->size != sizeof(boolean)) {
            return -EINVAL;
        }
        if (strcmp(value, "true") == 0) {
            boolean = true;
        } else if (strcmp(value, "false") == 0) {
            boolean = false;
        } else {
            return -EINVAL;
        }
        memcpy(field, &boolean, sizeof(boolean));
        return 0;
    case CONFIG_PARAM_TYPE_INT32:
        if (param->size != sizeof(integer)) {
            return -EINVAL;
        }
        errno = 0;
        number = strtol(value, &end, 10);
        if (end == value || *end != '\0') {
            return -EINVAL;
        }
        if (errno == ERANGE || number < INT32_MIN || number > INT32_MAX) {
            return -ERANGE;
        }
        integer = (int32_t)number;
        memcpy(field, &integer, sizeof(integer));
        return 0;
    case CONFIG_PARAM_TYPE_STRING:
        len = strlen(value);
        if (len >= param->size) {
            return -ENOSPC;
        }
        memset(field, 0, param->size);
        memcpy(field, value, len);
        return 0;
    default:
        return -EINVAL;
    }
}

/**
 * @brief Read and display a configuration parameter using its descriptor.
 *
 * @param shell Pointer to the shell instance.
 * @param config Configuration snapshot.
 * @param config_size Snapshot size in bytes.
 * @param param Parameter descriptor.
 *
 * @return 0 on success, negative errno on failure.
 */
static int get_param(const struct shell *shell, const void *config, size_t config_size, const struct config_param_descr *param)
{
    const unsigned char *field;
    int32_t integer;
    bool boolean;

    if (param == NULL || param->offset > config_size || param->size > config_size - param->offset) {
        return -EINVAL;
    }

    field = (const unsigned char *)config + param->offset;

    switch (param->type) {
    case CONFIG_PARAM_TYPE_BOOL:
        if (param->size != sizeof(boolean)) {
            return -EINVAL;
        }

        memcpy(&boolean, field, sizeof(boolean));
        shell_print(shell, "%s", boolean ? "true" : "false");
        return 0;

    case CONFIG_PARAM_TYPE_INT32:
        if (param->size != sizeof(integer)) {
            return -EINVAL;
        }

        memcpy(&integer, field, sizeof(integer));
        shell_print(shell, "%d", (int)integer);
        return 0;

    case CONFIG_PARAM_TYPE_STRING:
        if (memchr(field, '\0', param->size) == NULL) {
            return -EINVAL;
        }

        shell_print(shell, "%s", (const char *)field);
        return 0;

    default:
        return -EINVAL;
    }
}

/**
 * @brief Display current service configuration snapshots.
 * @param shell Shell instance.
 * @param argc Argument count.
 * @param argv Argument vector.
 * @return 0 on success, negative errno on failure.
 */
static int cmd_config_show(const struct shell *shell, size_t argc, char **argv)
{
    struct tcp_client_config client;
    struct tcp_server_config server;
    int ret;
    ARG_UNUSED(argv);
    if (argc != 1) {
        return -EINVAL;
    }
    ret = config_manager_get_tcp_client(&client);
    if (ret != 0) {
        shell_error(shell, "TCP Client read failed: %d", ret);
        return ret;
    }
    ret = config_manager_get_tcp_server(&server);
    if (ret != 0) {
        shell_error(shell, "TCP Server read failed: %d", ret);
        return ret;
    }
    shell_print(shell, "Runtime Configuration");
    shell_print(shell, "\nTCP Client:");
    shell_print(shell, "  Enabled: %s", client.enabled ? "true" : "false");
    shell_print(shell, "  Host: %s", client.host);
    shell_print(shell, "  Port: %d", (int)client.port);
    shell_print(shell, "  Connect Timeout: %d ms", (int)client.connect_timeout_ms);
    shell_print(shell, "  Reconnect Interval: %d ms", (int)client.reconnect_interval_ms);
    shell_print(shell, "\nTCP Server:");
    shell_print(shell, "  Enabled: %s", server.enabled ? "true" : "false");
    shell_print(shell, "  Bind Address: %s", server.bind_address);
    shell_print(shell, "  Port: %d", (int)server.port);
    shell_print(shell, "  Max Clients: %d", (int)server.max_clients);
    return 0;
}

/**
 * @brief Modify one parameter using its descriptor and service API.
 * @param shell Shell instance.
 * @param argc Argument count.
 * @param argv Argument vector.
 * @return 0 on success, negative errno on failure.
 */
static int cmd_config_set(const struct shell *shell, size_t argc, char **argv)
{
    const struct config_param_descr *param;
    int ret;

    if (argc != 4) {
        shell_error(shell, "Usage: config set <service> <parameter> <value>");
        return -EINVAL;
    }
    if (strcmp(argv[1], "tcp_client") == 0) {
        struct tcp_client_config client;
        param = find_param(tcp_client_params, ARRAY_SIZE(tcp_client_params), argv[2]);
        if (param == NULL) {
            goto unknown_parameter;
        }
        ret = config_manager_get_tcp_client(&client);
        if (ret == 0) {
            ret = set_param(&client, sizeof(client), param, argv[3]);
        }
        if (ret == 0) {
            ret = config_manager_set_tcp_client(&client);
        }
    } else if (strcmp(argv[1], "tcp_server") == 0) {
        struct tcp_server_config server;
        param = find_param(tcp_server_params, ARRAY_SIZE(tcp_server_params), argv[2]);
        if (param == NULL) {
            goto unknown_parameter;
        }
        ret = config_manager_get_tcp_server(&server);
        if (ret == 0) {
            ret = set_param(&server, sizeof(server), param, argv[3]);
        }
        if (ret == 0) {
            ret = config_manager_set_tcp_server(&server);
        }
    } else {
        shell_error(shell, "Unsupported service: %s", argv[1]);
        return -EINVAL;
    }
    if (ret != 0) {
        shell_error(shell, "Configuration update failed: %d", ret);
        return ret;
    }
    shell_print(shell, "%s.%s updated: %s", argv[1], argv[2], argv[3]);
    return 0;

unknown_parameter:
    shell_error(shell, "Unsupported parameter: %s", argv[2]);
    return -EINVAL;
}

/**
 * @brief Read one parameter using its descriptor and service API.
 *
 * @param shell Pointer to the shell instance.
 * @param argc Number of command arguments.
 * @param argv Array of command arguments.
 *
 * @return 0 on success, negative errno on failure.
 */
static int cmd_config_get(const struct shell *shell, size_t argc, char **argv)
{
    const struct config_param_descr *param;
    int ret;

    if (argc != 3) {
        shell_error(shell, "Usage: config get <service> <parameter>");
        return -EINVAL;
    }

    if (strcmp(argv[1], "tcp_client") == 0) {
        struct tcp_client_config client;

        param = find_param(tcp_client_params, ARRAY_SIZE(tcp_client_params), argv[2]);

        if (param == NULL) {
            goto unknown_parameter;
        }

        ret = config_manager_get_tcp_client(&client);

        if (ret == 0) {
            ret = get_param(shell, &client, sizeof(client), param);
        }

    } else if (strcmp(argv[1], "tcp_server") == 0) {
        struct tcp_server_config server;

        param = find_param(tcp_server_params, ARRAY_SIZE(tcp_server_params), argv[2]);

        if (param == NULL) {
            goto unknown_parameter;
        }

        ret = config_manager_get_tcp_server(&server);

        if (ret == 0) {
            ret = get_param(shell, &server, sizeof(server), param);
        }

    } else {
        shell_error(shell, "Unsupported service: %s", argv[1]);
        return -EINVAL;
    }

    if (ret != 0) {
        shell_error(shell, "Configuration read failed: %d", ret);
        return ret;
    }

    return 0;

unknown_parameter:
    shell_error(shell, "Unsupported parameter: %s", argv[2]);
    return -EINVAL;
}

SHELL_STATIC_SUBCMD_SET_CREATE(config_subcommands,
    SHELL_CMD_ARG(show, NULL, "Display runtime configuration", cmd_config_show, 1, 0),
    SHELL_CMD_ARG(get, NULL, "Read runtime configuration: <service> <parameter>", cmd_config_get, 3, 0),
    SHELL_CMD_ARG(set, NULL, "Modify runtime configuration: <service> <parameter> <value>", cmd_config_set, 4, 0),
    SHELL_SUBCMD_SET_END
);

SHELL_CMD_REGISTER(config,
                   &config_subcommands,
                   "Application configuration management",
                   NULL);
