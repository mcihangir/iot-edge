/* SPDX-License-Identifier: Apache-2.0 */
/** @file Host simulation of DFU calls, including failed writes and contention. */
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <errno.h>

#ifndef REAL_DFU_HEADER
#define BOOT_SWAP_TYPE_NONE 1
#define BOOT_SWAP_TYPE_TEST 2
#define BOOT_SWAP_TYPE_PERM 3
#define BOOT_SWAP_TYPE_REVERT 4
#define BOOT_SWAP_TYPE_FAIL 5
#define BOOT_UPGRADE_TEST 0
struct mcuboot_img_sem_ver { uint8_t major, minor; uint16_t revision; uint32_t build_num; };
struct mcuboot_img_header_v1 { uint32_t image_size; struct mcuboot_img_sem_ver sem_ver; };
struct mcuboot_img_header { uint32_t mcuboot_version; union { struct mcuboot_img_header_v1 v1; } h; };
#endif
#include "dfu_manager.h"

#define PARTITION_ID(x) x
#define slot0_partition 4
#define slot1_partition 5
#define PARTITION_SIZE(x) (960U * 1024U)
#define BOOT_MAGIC_GOOD 1
#define BOOT_MAGIC_UNSET 3
#define BOOT_FLAG_SET 1
#define BOOT_FLAG_UNSET 3
#define SYS_REBOOT_COLD 1
struct boot_swap_state { uint8_t magic, swap_type, copy_done, image_ok, image_num; };
static struct boot_swap_state secondary = {3, 1, 3, 3, 0}, primary = {1, 2, 1, 3, 0};
static int swap = BOOT_SWAP_TYPE_NONE, writes, resets, trailer_error, write_error, bad_id;
static bool confirmed = true, skip_write;
static size_t offset = 8192;
static uint32_t payload = 480000, active_size = 465000;
static uint8_t active_minor = 2;

typedef int atomic_t;
#define atomic_cas(p, old, value) (*(p) == (old) ? (*(p) = (value), true) : false)
#define atomic_get(p) (*(p))
#define atomic_clear(p) (*(p) = 0)
int mcuboot_swap_type(void) { return swap; }
bool boot_is_img_confirmed(void) { return confirmed; }
#ifdef UPDATE_TEST
static void sys_reboot(int type);
static uint32_t sys_get_le32(const uint8_t *p);
struct flash_area;
static int flash_area_open(int id, const struct flash_area **a);
static int flash_area_read(const struct flash_area *a, size_t off, void *p, size_t n);
static void flash_area_close(const struct flash_area *a);
#else
void sys_reboot(int type) { assert(type == SYS_REBOOT_COLD); resets++; }
struct flash_area { int unused; };
static struct flash_area fake;
static int raw_error;
static uint32_t magic_word = 0x96f3b83d;
static uint32_t sys_get_le32(const uint8_t *p) { (void)p; return magic_word; }
static int flash_area_open(int id, const struct flash_area **a) { assert(id==slot1_partition); *a=&fake; return 0; }
static int flash_area_read(const struct flash_area *a, size_t off, void *p, size_t n)
{
    assert(a==&fake && off==offset && p && n==4);
    return raw_error;
}
static void flash_area_close(const struct flash_area *a) { assert(a==&fake); }
#endif
size_t boot_get_image_start_offset(uint8_t id) { assert(id == slot1_partition); return offset; }

int boot_read_swap_state_by_id(int id, struct boot_swap_state *out)
{
    *out = id == slot0_partition ? primary : secondary;
    return trailer_error;
}

int boot_read_bank_header(uint8_t id, struct mcuboot_img_header *h, size_t size)
{
    assert(size == sizeof(*h));
    if (id == bad_id) {
        return -EIO;
    }
    *h = (struct mcuboot_img_header){.mcuboot_version = 1};
    h->h.v1.image_size = id == slot0_partition ? active_size : payload;
    h->h.v1.sem_ver.minor = id == slot0_partition ? active_minor : 3;
    return 0;
}

int boot_request_upgrade(int mode)
{
    struct dfu_status s;
    assert(mode == BOOT_UPGRADE_TEST);
    assert(dfu_manager_get_status(&s) == -EBUSY);
    assert(dfu_manager_request_test() == -EBUSY);
    assert(dfu_manager_confirm() == -EBUSY);
    assert(dfu_manager_reboot() == -EBUSY);
    writes++;
    if (!skip_write && !write_error) {
        swap = BOOT_SWAP_TYPE_TEST;
    }
    return write_error;
}

int boot_write_img_confirmed(void)
{
    writes++;
    if (!skip_write && !write_error) {
        confirmed = true;
        swap = BOOT_SWAP_TYPE_NONE;
    }
    return write_error;
}

struct shell { int dummy; };
#define ARG_UNUSED(x) ((void)(x))
#define shell_print(sh, ...) ((void)(sh), printf(__VA_ARGS__), puts(""))
#define shell_error shell_print
#define SHELL_STATIC_SUBCMD_SET_CREATE(...)
#define SHELL_CMD_REGISTER(...)
#include "dfu/dfu_manager.c"
#include "shell/shell_dfu.c"

int main(void)
{
    struct dfu_status s;
    assert(dfu_manager_get_status(NULL) == -EINVAL);
    assert(dfu_revert_trial()==-EPERM && !resets);
    assert(cmd_status(NULL, 1, NULL) == 0);
    assert(cmd_confirm(NULL, 1, NULL) == 0);
#ifndef UPDATE_TEST
    magic_word = 0xffffffff;
    assert(dfu_manager_get_status(&s)==0 && s.secondary_rc==-ENOENT);
    assert(dfu_manager_request_test()==-ENOENT);
    raw_error=-EIO;
    assert(dfu_manager_get_status(&s)==0 && s.secondary_rc==-EIO);
    raw_error=0;
    magic_word=0x96f3b83d;
#endif
    bad_id = slot0_partition;
    assert(dfu_manager_request_test() == -EIO);
    bad_id = slot1_partition;
    assert(dfu_manager_get_status(&s) == 0 && s.secondary_rc == -EIO);
    assert(dfu_manager_request_test() == -EIO);
    bad_id = 0;
    payload = 0;
    assert(dfu_manager_request_test() == -EBADMSG);
    payload = PARTITION_SIZE(slot1_partition);
    assert(dfu_manager_request_test() == -EBADMSG);
    payload = 480000;
    offset = 0;
    assert(dfu_manager_request_test() == -EIO);
    offset = 8192;
    secondary.image_ok = BOOT_FLAG_SET;
    assert(dfu_manager_request_test() == -EPERM);
    secondary.image_ok = BOOT_FLAG_UNSET;
    trailer_error = 1;
    assert(dfu_manager_request_test() == -EIO);
    trailer_error = 0;
    confirmed = false;
    assert(dfu_manager_request_test() == -EPERM);
    confirmed = true;
    for (swap = 2; swap <= 6; ++swap) {
        assert(dfu_manager_request_test() == -EPERM);
        assert(dfu_manager_confirm() == -EPERM);
    }
    swap = -EIO;
    assert(dfu_manager_request_test() == -EIO);
    assert(writes == 0);
    swap = BOOT_SWAP_TYPE_NONE;
    write_error = -EFAULT;
    assert(dfu_manager_request_test() == -EFAULT);
    write_error = 0;
    skip_write = true;
    assert(dfu_manager_request_test() == -EIO);
    skip_write = false;
    assert(cmd_test(NULL, 1, NULL) == 0);
    assert(dfu_manager_request_test() == -EPERM);
    assert(dfu_manager_confirm() == -EPERM);
    assert(writes == 3 && resets == 0);
    swap = BOOT_SWAP_TYPE_REVERT;
    confirmed = false;
    offset = 0;
    assert(dfu_manager_get_status(&s) == 0 && !s.confirmed && s.secondary_rc == 0);
    primary.copy_done = BOOT_FLAG_UNSET;
    assert(dfu_manager_confirm() == -EPERM);
    primary.copy_done = BOOT_FLAG_SET;
    trailer_error = 1;
    assert(dfu_manager_confirm() == -EIO && writes == 3);
    trailer_error = 0;
    skip_write = true;
    assert(dfu_manager_confirm() == -EIO);
    skip_write = false;
    assert(cmd_confirm(NULL, 1, NULL) == 0);
    assert(confirmed && dfu_manager_confirm() == -EALREADY);
    assert(cmd_reboot(NULL, 1, NULL) == -EIO); /* Mock reset returns. */
    assert(resets == 1 && writes == 5);
    puts("PASS: DFU guard, header, trailer, trial, confirmation and reset paths");
    return 0;
}
