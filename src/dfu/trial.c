/**
 * SPDX-License-Identifier: Apache-2.0
 * @file trial.c
 * @brief Correlate a downloaded image with its trial, health decision and outcome.
 * @author Mehmet Cihangir
 * @date 2026-12-23
 */
#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/storage/flash_map.h>
#include "dfu_manager.h"
#include "update_health.h"
#include "trial.h"
#include "staging.h"

LOG_MODULE_REGISTER(update_trial, CONFIG_APP_LOG_LEVEL);

#define TRIAL_KEY "fota/pending"
#define RECORD_V1 0x46540101U
#define TRIAL_MS 120000
#define STABLE_MS 10000
#define MIN_UPTIME_MS 30000

/* No URLs, credentials, or transient callback addresses cross a reset. */
struct trial_record {
    uint32_t format, id, route, size;
    struct mcuboot_img_sem_ver target;
    uint32_t seen;
};

static struct trial_record ticket;
static struct update_outcome outcome;
static uint32_t outcome_route;
static atomic_t outcome_pending, channel, route_key, heartbeat, online, initialized;
static K_SEM_DEFINE(started, 0, 1);
static bool startup_ok;
static bool storage_ok;

void update_health_started(bool ok)
{
    startup_ok = ok;
    k_sem_give(&started);
}

void update_health_offline(void)
{
    atomic_clear(&online);
}

void update_health_bind(uint32_t session, uint32_t route)
{
    update_health_offline();
    atomic_clear(&channel);
    atomic_set(&route_key, route);
    atomic_set(&channel, session);
}

bool update_health_poll(uint32_t session, struct update_outcome *out)
{
    if (!session || session != (uint32_t)atomic_get(&channel)) {
        return false;
    }
    atomic_set(&heartbeat, (uint32_t)k_uptime_get());
    atomic_set(&online, 1);
    if (atomic_get(&outcome_pending) && outcome_route == (uint32_t)atomic_get(&route_key)) {
        *out = outcome;
        atomic_clear(&outcome_pending);
        return true;
    }
    return false;
}

/** @brief Compare the full MCUboot version tuple in numeric order. */
static int compare_version(const struct mcuboot_img_sem_ver *a, const struct mcuboot_img_sem_ver *b)
{
    if (a->major != b->major) {
        return a->major > b->major ? 1 : -1;
    }
    if (a->minor != b->minor) {
        return a->minor > b->minor ? 1 : -1;
    }
    if (a->revision != b->revision) {
        return a->revision > b->revision ? 1 : -1;
    }
    return (a->build_num > b->build_num) - (a->build_num < b->build_num);
}

int trial_check_version(const uint8_t *header)
{
    struct mcuboot_img_header running;
    int rc = boot_read_bank_header(PARTITION_ID(slot0_partition), &running, sizeof(running));
    if (rc || running.mcuboot_version != 1U) {
        return -EIO;
    }
    ticket.target = (struct mcuboot_img_sem_ver){
        .major = header[20], .minor = header[21],
        .revision = sys_get_le16(header + 22), .build_num = sys_get_le32(header + 24)
    };
    ticket.size = sys_get_le32(header + 12);
    int order = compare_version(&ticket.target, &running.h.v1.sem_ver);
    return order > 0 ? 0 : (order == 0 ? -EALREADY : -EPERM);
}

int trial_capture(uint32_t session)
{
    if (!atomic_get(&initialized)) {
        return -EBUSY;
    }
    if (!storage_ok) {
        return -EIO;
    }
    if (!session || session != (uint32_t)atomic_get(&channel)) {
        return -ECANCELED;
    }
    ticket = (struct trial_record){ .format = RECORD_V1, .route = (uint32_t)atomic_get(&route_key) };
    return session == (uint32_t)atomic_get(&channel) ? 0 : -ECANCELED;
}

/** @brief Read a complete, versioned NVS entry. */
static int read_ticket(const char *key, size_t length, settings_read_cb read_cb, void *ctx, void *param)
{
    struct trial_record *r = param;
    if (!key || strcmp(key, "pending")) {
        return 0;
    }
    if (length != sizeof(*r) || read_cb(ctx, r, length) != (ssize_t)length || r->format != RECORD_V1 || r->seen > 1) {
        return -EBADMSG;
    }
    return 0;
}

/** @brief Write and read back the pending transaction before relying on it. */
static int save_ticket(void)
{
    struct trial_record check = {0};
    int rc = settings_save_one(TRIAL_KEY, &ticket, sizeof(ticket));
    if (!rc) {
        rc = settings_load_subtree_direct("fota", read_ticket, &check);
    }
    return rc ? rc : (memcmp(&ticket, &check, sizeof(check)) ? -EIO : 0);
}

int trial_arm(uint32_t id)
{
    ticket.id = id;
    return save_ticket();
}

void trial_cancel(void)
{
    if (settings_delete(TRIAL_KEY)) {
        LOG_ERR("Pending update record cleanup failed");
        storage_ok = false;
    }
}

/** @brief Publish one outcome to the matching command channel on this boot. */
static void complete(const char *status, int result)
{
    outcome = (struct update_outcome){ .id = ticket.id, .status = status, .result = result };
    outcome_route = ticket.route;
    LOG_INF("id=%u %s rc=%d", (unsigned)ticket.id, status, result);
    atomic_set(&outcome_pending, 1);
    trial_cancel();
}

/** @brief Require a fresh heartbeat on one subscribed session for a continuous interval. */
static bool healthy(void)
{
    uint32_t session = 0;
    int64_t since = 0;
    while (startup_ok && k_uptime_get() < TRIAL_MS) {
        int64_t now = k_uptime_get();
        uint32_t current = (uint32_t)atomic_get(&channel);
        uint32_t age = (uint32_t)now - (uint32_t)atomic_get(&heartbeat);
        if (!atomic_get(&online) || !current || ticket.route != (uint32_t)atomic_get(&route_key) || age > 3000) {
            session = 0;
        } else if (session != current) {
            session = current;
            since = now;
        } else if (now >= MIN_UPTIME_MS && now - since >= STABLE_MS) {
            return true;
        }
        k_msleep(500);
    }
    return false;
}

/** @brief Only reset a still-unconfirmed REVERT trial. Never reset a confirmed boot. */
static void rollback(void)
{
    int rc = -EBUSY;
    for (unsigned i = 0; i < 10 && rc == -EBUSY; i++) {
        rc = dfu_revert_trial();
        if (rc == -EBUSY) {
            k_msleep(100);
        }
    }
    LOG_ERR("Trial reset returned: %d, inspect dfu status", rc);
}

/** @brief Match the active signed header before allowing automatic confirmation. */
static void supervise(void)
{
    struct dfu_status state;
    int rc = -EBUSY;
    for (unsigned i = 0; i < 10 && rc == -EBUSY; i++) {
        rc = dfu_manager_get_status(&state);
        if (rc == -EBUSY) {
            k_msleep(100);
        }
    }
    if (rc) {
        LOG_ERR("Boot state unavailable: %d", rc);
        rollback();
        storage_ok = false;
        return;
    }
    bool trial = !state.confirmed && state.swap_type == BOOT_SWAP_TYPE_REVERT;
    if (!storage_ok) {
        if (trial) {
            rollback();
        }
        return;
    }
    if (!ticket.format) {
        return; /* Explicit local trials stay under operator control. */
    }
    bool match = state.primary.image_size == ticket.size && !compare_version(&state.primary.sem_ver, &ticket.target);
    if (state.confirmed && state.swap_type == BOOT_SWAP_TYPE_NONE) {
        if (match) {
            complete("confirmed", 0);
        } else {
            complete(ticket.seen ? "rolled_back" : "not_applied", -ECANCELED);
        }
        return;
    }
    if (!trial || !match) {
        LOG_ERR("Unexpected boot state for pending update");
        if (trial) {
            rollback();
        }
        return;
    }
    ticket.seen = 1;
    LOG_INF("id=%u trial health check", (unsigned)ticket.id);
    if (save_ticket() || !healthy()) {
        LOG_ERR("Trial did not pass health checks, requesting rollback");
        rollback();
        return;
    }
    rc = dfu_manager_confirm();
    if (!rc || rc == -EALREADY) {
        complete("confirmed", 0);
        return;
    }
    LOG_ERR("Trial confirmation failed: %d", rc);
    rollback();
}

void trial_monitor(void)
{
    if (k_sem_take(&started, K_MSEC(TRIAL_MS))) {
        LOG_ERR("Startup deadline expired");
        rollback();
        return;
    }
    int rc = settings_subsys_init();
    if (!rc) {
        rc = settings_load_subtree_direct("fota", read_ticket, &ticket);
    }
    storage_ok = rc == 0;
    if (rc) {
        LOG_ERR("Update storage unavailable: %d", rc);
    }
    supervise();
    atomic_set(&initialized, 1);
}
