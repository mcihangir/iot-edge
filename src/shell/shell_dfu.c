/**
 * SPDX-License-Identifier: Apache-2.0
 * @file shell_dfu.c
 * @brief Local firmware update controls for a trusted console.
 */

#include <errno.h>
#include <zephyr/shell/shell.h>
#include "dfu_manager.h"

/** @brief Format the action MCUboot currently plans for the next boot. */
static const char *swap_name(int type)
{
    switch (type) {
    case BOOT_SWAP_TYPE_NONE:
        return "NONE";
    case BOOT_SWAP_TYPE_TEST:
        return "TEST";
    case BOOT_SWAP_TYPE_PERM:
        return "PERM";
    case BOOT_SWAP_TYPE_REVERT:
        return "REVERT";
    case BOOT_SWAP_TYPE_FAIL:
        return "FAIL";
    default:
        return "UNKNOWN";
    }
}

/** @brief Print version and payload length from the signed image header. */
static void show_image(const struct shell *sh, const char *label, const struct mcuboot_img_header_v1 *img)
{
    const struct mcuboot_img_sem_ver *v = &img->sem_ver;

    shell_print(sh, "%s: %u.%u.%u+%u (%u bytes)", label, (unsigned)v->major,
                (unsigned)v->minor, (unsigned)v->revision, (unsigned)v->build_num,
                (unsigned)img->image_size);
}

/** @brief Inspect both slots without changing flash. */
static int cmd_status(const struct shell *sh, size_t argc, char **argv)
{
    ARG_UNUSED(argc);
    ARG_UNUSED(argv);
    struct dfu_status status;
    int rc = dfu_manager_get_status(&status);

    if (rc != 0) {
        shell_error(sh, "Cannot read boot status (%d)", rc);
        return rc;
    }
    show_image(sh, "Running (slot 0)", &status.primary);
    shell_print(sh, "Confirmed: %s", status.confirmed ? "yes" : "no or unreadable");
    shell_print(sh, "Next swap: %s", swap_name(status.swap_type));
    if (status.secondary_rc == 0) {
        show_image(sh, "Slot 1 header", &status.secondary);
    } else if (status.secondary_rc == -ENOENT && status.swap_type == BOOT_SWAP_TYPE_NONE) {
        shell_print(sh, "Slot 1: no staged image at update offset");
    } else {
        shell_print(sh, "Slot 1: header unavailable (%d)", status.secondary_rc);
    }
    return 0;
}

/** @brief Schedule a trial without resetting the board. */
static int cmd_test(const struct shell *sh, size_t argc, char **argv)
{
    ARG_UNUSED(argc);
    ARG_UNUSED(argv);
    int rc = dfu_manager_request_test();

    if (rc != 0) {
        shell_error(sh, "Test request failed (%d). Check dfu status and staged image.", rc);
        return rc;
    }
    shell_print(sh, "Trial pending. Use dfu reboot when ready.");
    return 0;
}

/** @brief Confirm the running trial only on explicit request. */
static int cmd_confirm(const struct shell *sh, size_t argc, char **argv)
{
    ARG_UNUSED(argc);
    ARG_UNUSED(argv);
    int rc = dfu_manager_confirm();

    if (rc == -EALREADY) {
        shell_print(sh, "Already confirmed.");
        return 0;
    }
    if (rc != 0) {
        shell_error(sh, "Confirmation failed (%d). Check dfu status.", rc);
        return rc;
    }
    shell_print(sh, "Running trial confirmed.");
    return 0;
}

/** @brief Request an immediate cold reset. */
static int cmd_reboot(const struct shell *sh, size_t argc, char **argv)
{
    ARG_UNUSED(argc);
    ARG_UNUSED(argv);
    int rc = dfu_manager_reboot();

    shell_error(sh, "Reset failed (%d)", rc);
    return rc;
}

SHELL_STATIC_SUBCMD_SET_CREATE(dfu_subcommands,
    SHELL_CMD_ARG(status, NULL, "Read boot state and image headers", cmd_status, 1, 0),
    SHELL_CMD_ARG(test, NULL, "Schedule a staged image for trial", cmd_test, 1, 0),
    SHELL_CMD_ARG(confirm, NULL, "Keep the running trial", cmd_confirm, 1, 0),
    SHELL_CMD_ARG(reboot, NULL, "Reset immediately; unconfirmed trial will revert", cmd_reboot, 1, 0),
    SHELL_SUBCMD_SET_END
);

SHELL_CMD_REGISTER(dfu, &dfu_subcommands, "Firmware update control", NULL);
