/**
 * SPDX-License-Identifier: Apache-2.0
 * @file dfu_manager.c
 * @brief Single-image, swap-using-offset firmware controls.
 */

#include <errno.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/reboot.h>
#include <bootutil/bootutil_public.h>

#include "dfu_manager.h"

/* Never queue a second command behind flash I/O. */
static atomic_t busy;

/** @brief Read metadata only. Zephyr applies the current swap offset. */
static int read_header(uint8_t id, size_t capacity, struct mcuboot_img_header_v1 *out)
{
    struct mcuboot_img_header header;
    int rc = boot_read_bank_header(id, &header, sizeof(header));

    if (rc != 0) {
        return rc;
    }
    if (header.mcuboot_version != 1U) {
        return -ENOTSUP;
    }
    if (header.h.v1.image_size <= 8U || header.h.v1.image_size >= capacity) {
        return -EBADMSG;
    }
    *out = header.h.v1;
    return 0;
}

/** @brief Snapshot the running image and swap state with the guard held. */
static int read_running(struct dfu_status *status)
{
    status->swap_type = mcuboot_swap_type();
    if (status->swap_type < 0) {
        return status->swap_type;
    }
    status->confirmed = boot_is_img_confirmed();
    return read_header(PARTITION_ID(slot0_partition), PARTITION_SIZE(slot0_partition), &status->primary);
}

/** @brief Inspect Slot 1 without assuming that it holds a new update. */
static int read_secondary(struct dfu_status *status)
{
    size_t offset = boot_get_image_start_offset(PARTITION_ID(slot1_partition));
    size_t size = PARTITION_SIZE(slot1_partition);

    /* Offset zero is expected during revert. Otherwise it may indicate an I/O error. */
    if (offset >= size || (offset == 0U && status->swap_type != BOOT_SWAP_TYPE_REVERT)) {
        return -EIO;
    }
    return read_header(PARTITION_ID(slot1_partition), size - offset, &status->secondary);
}

int dfu_manager_get_status(struct dfu_status *status)
{
    if (status == NULL) {
        return -EINVAL;
    }
    if (!atomic_cas(&busy, 0, 1)) {
        return -EBUSY;
    }

    *status = (struct dfu_status){0};
    int rc = read_running(status);

    if (rc == 0) {
        status->secondary_rc = read_secondary(status);
    }
    atomic_clear(&busy);
    return rc;
}

/** @brief Reject stale flags before setting magic, especially a leftover image_ok. */
static int check_secondary_trailer(void)
{
    struct boot_swap_state state;

    if (boot_read_swap_state_by_id(PARTITION_ID(slot1_partition), &state) != 0) {
        return -EIO;
    }
    if (state.magic != BOOT_MAGIC_UNSET || state.image_ok != BOOT_FLAG_UNSET || state.copy_done != BOOT_FLAG_UNSET || state.swap_type != BOOT_SWAP_TYPE_NONE) {
        return -EPERM;
    }
    return 0;
}

int dfu_manager_request_test(void)
{
    struct dfu_status status;

    if (!atomic_cas(&busy, 0, 1)) {
        return -EBUSY;
    }
    int rc = read_running(&status);

    if (rc == 0 && (status.swap_type != BOOT_SWAP_TYPE_NONE || !status.confirmed)) {
        rc = -EPERM;
    }
    if (rc == 0) {
        rc = read_secondary(&status);
    }
    if (rc == 0) {
        rc = check_secondary_trailer();
    }
    if (rc == 0) {
        rc = boot_request_upgrade(BOOT_UPGRADE_TEST);
        if (rc == 0 && mcuboot_swap_type() != BOOT_SWAP_TYPE_TEST) {
            rc = -EIO;
        }
    }
    atomic_clear(&busy);
    return rc;
}

/** @brief Verify an actual trial because a failed confirmation read also returns false. */
static int confirm_trial(void)
{
    struct boot_swap_state state;

    if (boot_read_swap_state_by_id(PARTITION_ID(slot0_partition), &state) != 0) {
        return -EIO;
    }
    if (state.magic != BOOT_MAGIC_GOOD || state.copy_done != BOOT_FLAG_SET || state.image_ok != BOOT_FLAG_UNSET) {
        return -EPERM;
    }
    int rc = boot_write_img_confirmed();

    if (rc == 0 && (!boot_is_img_confirmed() || mcuboot_swap_type() != BOOT_SWAP_TYPE_NONE)) {
        return -EIO;
    }
    return rc;
}

int dfu_manager_confirm(void)
{
    struct dfu_status status;

    if (!atomic_cas(&busy, 0, 1)) {
        return -EBUSY;
    }
    int rc = read_running(&status);

    if (rc == 0) {
        if (status.confirmed && status.swap_type == BOOT_SWAP_TYPE_NONE) {
            rc = -EALREADY;
        } else if (status.confirmed || status.swap_type != BOOT_SWAP_TYPE_REVERT) {
            rc = -EPERM;
        } else {
            rc = confirm_trial();
        }
    }
    atomic_clear(&busy);
    return rc;
}

int dfu_manager_reboot(void)
{
    if (!atomic_cas(&busy, 0, 1)) {
        return -EBUSY;
    }
    sys_reboot(SYS_REBOOT_COLD);
    atomic_clear(&busy);
    return -EIO;
}
