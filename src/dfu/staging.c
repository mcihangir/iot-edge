/**
 * SPDX-License-Identifier: Apache-2.0
 * @file staging.c
 * @brief H563ZI offset-swap staging with delayed header commit.
 * @author Mehmet Cihangir
 * @date 2026-12-21
 */
#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/dfu/mcuboot.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/byteorder.h>
#include "staging.h"
#include "image_hash.h"
#include "trial.h"

/* H563ZI swap-offset geometry. Leave three whole sectors for the trailer. */
#define STAGE_SECONDARY PARTITION_ID(slot1_partition)
#define STAGE_PAGE 8192U
#define STAGE_UNIT 16U
#define STAGE_LIMIT (PARTITION_SIZE(slot1_partition) - 3U * STAGE_PAGE)
static const struct flash_area *area;
static size_t size, written, fill;
static uint8_t first[STAGE_UNIT] __aligned(16);
static uint8_t block[256] __aligned(16);

/**
 * @brief Close the current attempt without changing boot flags.
 */
void stage_close(void)
{
    if (area) {
        flash_area_close(area);
        area = NULL;
    }
}

/**
 * @brief Check image size and the board-specific flash geometry.
 * @param length Declared image length.
 * @return Zero on success or negative errno.
 */
int stage_begin(size_t length)
{
    if (length < 1024 + 9 + 4 || length > STAGE_LIMIT - STAGE_PAGE) {
        return -EFBIG;
    }
    if (boot_get_image_start_offset(STAGE_SECONDARY) != STAGE_PAGE) {
        return -EIO;
    }
    int rc = flash_area_open(STAGE_SECONDARY, &area);
    if (rc) {
        area = NULL;
        return -EIO;
    }
    size_t align = flash_area_align(area);
    if (area->fa_size != 960U * 1024U || !align || STAGE_UNIT % align) {
        return -ENOTSUP;
    }
    size = length;
    written = fill = 0;
    return 0;
}

/**
 * @brief Write aligned data and compare it to flash readback.
 * @param off Relative offset from the staged header.
 * @param p Input bytes or cursor.
 * @param n Byte count.
 * @return Zero on success or negative errno.
 */
static int write_checked(size_t off, const uint8_t *p, size_t n)
{
    uint8_t check[64];
    if (flash_area_write(area, STAGE_PAGE + off, p, n)) {
        return -EIO;
    }
    for (size_t i = 0; i < n; i += sizeof(check)) {
        size_t len = MIN(n - i, sizeof(check));
        if (flash_area_read(area, STAGE_PAGE + off + i, check, len) || memcmp(check, p + i, len)) {
            return -EIO;
        }
    }
    return 0;
}

/**
 * @brief Erase on demand and withhold the first flash write unit.
 * @return Zero on success or negative errno.
 */
static int store_block(void)
{
    size_t off = written - fill;
    size_t skip = 0;
    if (!off) {
        memcpy(first, block, STAGE_UNIT);
        uint32_t payload = sys_get_le32(first + 12);
        if (sys_get_le32(first) != 0x96f3b83dU || sys_get_le16(first + 8) != 1024 || payload <= 8 || payload > size - 1028 || sys_get_le32(block + 16)) {
            return -EBADMSG;
        }
        int rc = trial_check_version(block);
        if (rc) {
            return rc;
        }
        /* Invalidate any old candidate first, then clear swap metadata. */
        if (flash_area_erase(area, STAGE_PAGE, STAGE_PAGE) || flash_area_erase(area, STAGE_LIMIT, 3 * STAGE_PAGE) || flash_area_erase(area, 0, STAGE_PAGE)) {
            return -EIO;
        }
        skip = STAGE_UNIT;
    } else if (off % STAGE_PAGE == 0 && flash_area_erase(area, STAGE_PAGE + off, STAGE_PAGE)) {
        return -EIO;
    }
    size_t n = ROUND_UP(fill, STAGE_UNIT);
    memset(block + fill, 0xff, n - fill);
    fill = 0;
    return write_checked(off + skip, block + skip, n - skip);
}

/**
 * @brief Accumulate arbitrary fragments and pad only the last write.
 * @param p Input bytes or cursor.
 * @param n Byte count.
 * @return Zero on success or negative errno.
 */
int stage_write(const uint8_t *p, size_t n)
{
    if (!area || n > size - written) {
        return -EFBIG;
    }
    while (n) {
        size_t take = MIN(n, sizeof(block) - fill);
        memcpy(block + fill, p, take);
        fill += take;
        written += take;
        p += take;
        n -= take;
        if (fill == sizeof(block) || written == size) {
            int rc = store_block();
            if (rc) {
                return rc;
            }
        }
    }
    return 0;
}

/**
 * @brief Check exact TLV extent, SHA-256 and RSA-2048 signature presence.
 * @param end Offset of the regular TLV header.
 * @param digest Computed SHA-256.
 * @param deadline Absolute uptime limit in milliseconds.
 * @return Zero on success or negative errno.
 */
static int verify_tlv(size_t end, const uint8_t digest[32], int64_t deadline)
{
    bool hash = false, signature = false;
    uint8_t entry[4];
    if (flash_area_read(area, STAGE_PAGE + end, entry, 4)) {
        return -EIO;
    }
    if (sys_get_le16(entry) != 0x6907 || sys_get_le16(entry + 2) != size - end) {
        return -EBADMSG;
    }
    size_t pos = end + 4;
    while (pos < size) {
        if (k_uptime_get() >= deadline) {
            return -ETIMEDOUT;
        }
        if (size - pos < 4 || flash_area_read(area, STAGE_PAGE + pos, entry, 4)) {
            return -EBADMSG;
        }
        size_t n = sys_get_le16(entry + 2);
        pos += 4;
        if (!n || n > size - pos) {
            return -EBADMSG;
        }
        if (sys_get_le16(entry) == 0x10) {
            if (hash || n != 32 || flash_area_read(area, STAGE_PAGE + pos, block, n) || memcmp(block, digest, n)) {
                return -EBADMSG;
            }
            hash = true;
        } else if (sys_get_le16(entry) == 0x20) {
            if (signature || n != 256) {
                return -EBADMSG;
            }
            signature = true;
        }
        pos += n;
    }
    return hash && signature ? 0 : -EBADMSG;
}

/**
 * @brief Check the on-flash body and commit the header last.
 * @param deadline Absolute uptime limit in milliseconds.
 * @return Zero on success or negative errno.
 */
int stage_finish(int64_t deadline)
{
    if (!area || written != size || fill) {
        return -EBADMSG;
    }
    size_t end = 1024U + sys_get_le32(first + 12) + sys_get_le16(first + 10);
    if (end > size - 4) {
        return -EBADMSG;
    }
    struct image_hash hash;
    uint8_t digest[32];
    image_hash_init(&hash);
    image_hash_add(&hash, first, STAGE_UNIT);
    for (size_t pos = STAGE_UNIT; pos < end; pos += sizeof(block)) {
        size_t n = MIN(end - pos, sizeof(block));
        if (k_uptime_get() >= deadline) {
            return -ETIMEDOUT;
        }
        if (flash_area_read(area, STAGE_PAGE + pos, block, n)) {
            return -EIO;
        }
        image_hash_add(&hash, block, n);
    }
    image_hash_end(&hash, digest);
    int rc = verify_tlv(end, digest, deadline);
    if (!rc && k_uptime_get() >= deadline) {
        rc = -ETIMEDOUT;
    }
    if (!rc) {
        rc = write_checked(0, first, STAGE_UNIT);
    }
    return rc;
}
