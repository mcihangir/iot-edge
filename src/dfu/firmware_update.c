/**
 * SPDX-License-Identifier: Apache-2.0
 * @file firmware_update.c
 * @brief One update worker with bounded attempts and live status.
 * @author Mehmet Cihangir
 * @date 2026-12-21
 */
#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include "firmware_update.h"
#include "download.h"
#include "staging.h"
#include "trial.h"
#include <zephyr/sys/reboot.h>
#include <zephyr/dfu/mcuboot.h>

LOG_MODULE_REGISTER(firmware_update, CONFIG_APP_LOG_LEVEL);

static struct download transfer;
static struct update_event event;
static update_listener_t notify;
static char address[192];
static size_t expected, received;
static K_SEM_DEFINE(update_start, 0, 1);

/**
 * @brief Notify the caller with the current attempt state.
 * @param status Phase name.
 * @param result Operation result.
 */
static void report(const char *status, int result)
{
    event.status = status;
    event.result = result;
    event.protocol_code = transfer.status;
    LOG_INF("id=%u %s %u%% rc=%d code=%d", (unsigned)event.id, status, event.progress, result, transfer.status);
    notify(&event);
}

/**
 * @brief Check size and prepare secondary storage.
 * @param size Declared image size in bytes.
 * @return Zero on success or negative errno.
 */
static int begin(size_t size)
{
    int rc = stage_begin(size);
    if (!rc) {
        expected = size;
        received = 0;
        report("downloading", 0);
    }
    return rc;
}

/**
 * @brief Stage bytes and report completed ten percent intervals.
 * @param data Input bytes.
 * @param len Fragment size in bytes.
 * @return Zero on success or negative errno.
 */
static int write_fragment(const uint8_t *data, size_t len)
{
    int rc = stage_write(data, len);
    if (!rc) {
        received += len;
        unsigned progress = (received * 10U / expected) * 10U;
        if (progress > event.progress && progress < 100) {
            event.progress = progress;
            report("downloading", 0);
        }
    }
    return rc;
}

/**
 * @brief Select failures eligible for another attempt.
 * @param rc Negative error code.
 * @return True for a retryable error.
 */
static bool transient(int rc)
{
    return rc == -ETIMEDOUT || rc == -ENETDOWN || rc == -ENETUNREACH || rc == -EHOSTUNREACH ||
           rc == -EAGAIN || rc == -ECONNREFUSED || rc == -ECONNRESET || rc == -ENOTCONN ||
           rc == -ECONNABORTED || rc == -ENOBUFS || rc == -EPIPE;
}

/**
 * @brief Download, verify and schedule one trial within the total budget.
 * @return Zero on success or negative errno.
 */
static int run_update(void)
{
    const int delay[] = {5000, 15000};
    for (unsigned i = 0; ; i++) {
        event.progress = 0;
        transfer.status = 0;
        report("connecting", 0);
        int rc = download_run(&transfer);
        if (!rc) {
            report("verifying", 0);
            rc = stage_finish(transfer.deadline);
        }
        stage_close();
        if (!rc) {
            if (k_uptime_get() >= transfer.deadline) {
                return -ETIMEDOUT;
            }
            rc = trial_arm(event.id);
            if (!rc) {
                rc = k_uptime_get() >= transfer.deadline ? -ETIMEDOUT : dfu_schedule_locked();
            }
            if (rc && mcuboot_swap_type() == BOOT_SWAP_TYPE_NONE) {
                trial_cancel();
            }
            return rc;
        }
        if (k_uptime_get() >= transfer.deadline) {
            return -ETIMEDOUT;
        }
        if (rc == -EALREADY || rc == -EPERM) {
            LOG_WRN("Full updates require a newer image version");
        }
        if (!transient(rc) || i >= ARRAY_SIZE(delay)) {
            return rc;
        }
        if (k_uptime_get() + delay[i] >= transfer.deadline) {
            return -ETIMEDOUT;
        }
        report("retry", rc);
        k_msleep(delay[i]);
    }
}

/**
 * @brief Check the shared DFU guard.
 * @return True while DFU is reserved.
 */
bool firmware_update_busy(void)
{
    return dfu_busy();
}

/**
 * @brief Reserve DFU and copy a request before queuing its acknowledgement.
 * @param url Absolute URL.
 * @param id Request identifier.
 * @param session Caller routing token.
 * @param listener Nonblocking status callback.
 * @return Zero on success or negative errno.
 */
int firmware_update_prepare(const char *url, uint32_t id, uint32_t session, update_listener_t listener)
{
    if (!url || !listener || strlen(url) >= sizeof(address)) {
        return -EINVAL;
    }
    int rc = dfu_reserve();
    if (rc) {
        return rc;
    }
    strcpy(address, url);
    rc = download_parse(&transfer, address);
    if (!rc) {
        rc = trial_capture(session);
    }
    if (rc) {
        dfu_release();
        return rc;
    }
    transfer.deadline = k_uptime_get() + 300000;
    transfer.begin = begin;
    transfer.write = write_fragment;
    transfer.status = 0;
    event = (struct update_event){ .id = id, .session = session, .ftp = transfer.ftp };
    notify = listener;
    return 0;
}

/**
 * @brief Start a prepared transfer or cancel the reservation on queue failure.
 * @param queued True if the initial reply was queued.
 */
void firmware_update_start(bool queued)
{
    if (queued) {
        k_sem_give(&update_start);
    } else {
        dfu_release();
    }
}

/** @brief Keep the writer reservation until reset or terminal failure. */
static void process_update(void)
{
    int rc = run_update();
    if (!rc) {
        event.progress = 100;
        report("rebooting", 0);
        /* Give the MQTT owner a bounded opportunity to drain the snapshot. */
        k_msleep(2000);
        if (mcuboot_swap_type() == BOOT_SWAP_TYPE_TEST) {
            sys_reboot(SYS_REBOOT_COLD);
        }
        rc = -EIO; /* Only reached if TEST disappeared or reset failed. */
    }
    report("failed", rc);
    dfu_release();
}

/**
 * @brief Process one request at a time outside the command thread.
 * @param a Unused thread argument.
 * @param b Unused thread argument.
 * @param c Unused thread argument.
 */
static void update_worker(void *a, void *b, void *c)
{
    ARG_UNUSED(a);
    ARG_UNUSED(b);
    ARG_UNUSED(c);
    trial_monitor();
    for (;;) {
        k_sem_take(&update_start, K_FOREVER);
        process_update();
    }
}

K_THREAD_DEFINE(firmware_tid, 4096, update_worker, NULL, NULL, NULL, 9, 0, 0);
