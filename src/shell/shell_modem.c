/* SPDX-License-Identifier: Apache-2.0 */

/**
 * @file shell_modem.c
 * @brief Manual modem AT commands through the existing Zephyr shell.
 */

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <zephyr/shell/shell.h>

#include "modem_manager.h"

#define AT_RESPONSE_LINE_SIZE 256

/* Used only in the modem worker's receive callback. */
static char response_line[AT_RESPONSE_LINE_SIZE];
static size_t response_len;

/** @brief Print complete response lines without replacing the shell UART. */
static void modem_shell_rx(const uint8_t *data, size_t len, void *user_data)
{
    const struct shell *sh = user_data;

    for (size_t i = 0; i < len; i++) {
        if (data[i] == '\r' || data[i] == '\n') {
            if (response_len > 0) {
                response_line[response_len] = '\0';
                shell_print(sh, "%s", response_line);
                response_len = 0;
            }
            continue;
        }

        response_line[response_len++] = (char)data[i];

        if (response_len == sizeof(response_line) - 1) {
            response_line[response_len] = '\0';
            shell_print(sh, "%s", response_line);
            response_len = 0;
        }
    }
}

/** @brief Show pipe status or submit a raw AT command. */
static int cmd_modem(const struct shell *sh, size_t argc, char **argv)
{
    int ret;

    if (argc == 1 || argv[1][0] == '\0') {
        shell_print(sh, "Modem pipe: %s",
                    modem_manager_is_ready() ? "READY" : "NOT READY");
        shell_print(sh, "Data session: %s", modem_manager_status());
        return 0;
    }

    /* The raw shell argument preserves AT parameter quotation marks. */
    ret = modem_manager_send_at(argv[1], modem_shell_rx, (void *)sh);

    if (ret < 0) {
        if (ret == -ENOTCONN) {
            shell_error(sh, "Modem pipe not ready");
        } else {
            shell_error(sh, "AT command submission failed: %d", ret);
        }

        return ret;
    }

    /* The modem response will be printed by the receive worker. */
    return 0;
}

#if defined(CONFIG_SHELL_ALIASES)

extern int __real_z_shell_expand_alias(char *cmd_buf,
                                      size_t cmd_buf_size);

/**
 * @brief Redirect direct AT commands to the modem shell command.
 *
 * @details Intercepts Zephyr shell alias expansion through the
 * GNU linker wrapper without modifying Zephyr source code.
 *
 * @param cmd_buf Shell command buffer.
 * @param cmd_buf_size Total command buffer capacity.
 *
 * @return 0 on successful AT command expansion,
 *         or the original alias expansion result.
 */
int __wrap_z_shell_expand_alias(char *cmd_buf,
                               size_t cmd_buf_size)
{
    if (strncmp(cmd_buf, "AT", 2) == 0) {
        size_t len = strlen(cmd_buf);

        if (len + 7 > cmd_buf_size) {
            return -E2BIG;
        }

        memmove(cmd_buf + 6, cmd_buf, len + 1);
        memcpy(cmd_buf, "modem ", 6);

        return 0;
    }

    return __real_z_shell_expand_alias(cmd_buf,
                                       cmd_buf_size);
}

#endif /* CONFIG_SHELL_ALIASES */

SHELL_CMD_ARG_REGISTER(modem, NULL,
                       "Show modem status or send an AT command: modem AT",
                       cmd_modem, 1, SHELL_OPT_ARG_RAW);