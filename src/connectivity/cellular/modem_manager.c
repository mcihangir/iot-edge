/*
 * Copyright (c) 2025 Netfeasa Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file modem_manager.c
 * @brief USB cellular modem initialization and pipe ownership.
 * @details One worker owns USB startup and modem pipe reopening.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include "config_manager.h"
#include "network_manager.h"

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/logging/log.h>
#include <zephyr/modem/backend/uart.h>
#include <zephyr/modem/pipe.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/usb/usbh.h>

#include "modem_manager.h"

LOG_MODULE_REGISTER(modem_manager, CONFIG_APP_LOG_LEVEL);

#include "progress_watch.h"

static int modem_watch = -1;


#define MODEM_UART_NAME             "usbh_vs_0"
#define MODEM_UART_RX_SIZE          1024
#define MODEM_UART_TX_SIZE          192
#define MODEM_STACK_SIZE            4096
#define MODEM_PRIORITY              7
#define MODEM_RETRY_MS              500

/* Thread-only API provided by the USB Host Vendor Serial driver. */
extern int usbh_vs_wait_ready(const struct device *dev);

USBH_CONTROLLER_DEFINE(host_ctx,
                       DEVICE_DT_GET(DT_NODELABEL(zephyr_uhc0)));

static struct modem_backend_uart uart_backend;

static uint8_t modem_uart_rx_buf[MODEM_UART_RX_SIZE];
static uint8_t modem_uart_tx_buf[MODEM_UART_TX_SIZE];

/* Never hold this lock while waiting for USB or modem events. */
K_MUTEX_DEFINE(modem_session_lock);
static atomic_t started;
static struct k_thread modem_thread;

K_THREAD_STACK_DEFINE(modem_stack, MODEM_STACK_SIZE);

/** @brief Attach the persistent UART backend once, before the first open. */
static struct modem_pipe *init_modem_pipe(const struct device *dev)
{
    struct modem_pipe *pipe;

    const struct modem_backend_uart_config config = {
        .uart = dev,
        .receive_buf = modem_uart_rx_buf,
        .receive_buf_size = sizeof(modem_uart_rx_buf),
        .transmit_buf = modem_uart_tx_buf,
        .transmit_buf_size = sizeof(modem_uart_tx_buf),
    };

    pipe = modem_backend_uart_init(&uart_backend, &config);

    if (pipe == NULL) {
        return NULL;
    }

    at_client_attach(pipe);

    return pipe;
}

/* The modem worker is the sole writer of command and response state. */
enum phase {
    OFFLINE, DISABLED, PROBING, SIM_ABSENT, SIM_LOCKED, SIM_WAIT,
    REGISTERING, PROFILE, PROFILE_ERROR, DATA_READY, STARTING, ACTIVE, RETRY
};

static const char *const phases[] = {
    "OFFLINE", "DISABLED", "PROBING", "SIM_ABSENT", "SIM_LOCKED", "SIM_WAIT",
    "REGISTERING", "PROFILE", "PROFILE_ERROR", "DATA_READY", "STARTING", "ECM_ACTIVE", "RETRY"
};

struct request {
    char command[192];
    at_client_rx_cb_t callback;
    void *context;
};

static struct request manual;
static bool pending;
static atomic_t state;
static atomic_t revision;
static atomic_val_t snapshot;
static struct cellular_config profile;
static bool auth_applied;
static bool initialized;
static bool resync;
static uint32_t session_dns[2];
static struct {
    char line[320];
    size_t length;
    bool overflow;
    bool listening;
    int result;
    int sim;
    int registration;
    int ecm;
    int auth;
    bool cid;
    bool malformed;
    bool matching;
    bool user_matches;
    bool read_dns;
    uint32_t dns[2];
    const char *registration_prefix;
    struct request *raw;
} reply;

const char *modem_manager_status(void)
{
    return phases[atomic_get(&state)];
}

bool modem_manager_ecm_active(void)
{
    return at_client_is_ready() && atomic_get(&state) == ACTIVE;
}

int modem_manager_get_dns(uint32_t servers[2])
{
    if (k_mutex_lock(&modem_session_lock, K_NO_WAIT) != 0) {
        return -EAGAIN;
    }
    bool valid = modem_manager_ecm_active() && session_dns[0];

    if (valid) {
        memcpy(servers, session_dns, sizeof(session_dns));
    }
    k_mutex_unlock(&modem_session_lock);
    return valid;
}

void modem_manager_refresh(void)
{
    atomic_inc(&revision);
    at_client_wake();
}

static void transition(enum phase next)
{
    enum phase previous = atomic_set(&state, next);

    if (previous == ACTIVE && next != ACTIVE) {
        k_mutex_lock(&modem_session_lock, K_FOREVER);
        memset(session_dns, 0, sizeof(session_dns));
        k_mutex_unlock(&modem_session_lock);
    }
    if (previous != next) {
        LOG_INF("Data session: %s", phases[next]);
#if defined(CONFIG_APP_NETWORKING)
        if (previous == ACTIVE) {
            network_manager_ecm_lost();
        } else if (next == ACTIVE) {
            network_manager_refresh();
        }
#endif
    }
}

/** @brief Consume one unquoted number or quoted string from a response. */
static char *token(char **cursor)
{
    char *s = *cursor;
    char *end;

    if (!s) {
        return NULL;
    }
    while (*s == ' ') {
        ++s;
    }
    if (*s == '"') {
        end = strchr(++s, '"');
        if (!end || (end[1] && end[1] != ',')) {
            return NULL;
        }
        *cursor = end[1] ? end + 2 : NULL;
        *end = 0;
    } else {
        end = strchr(s, ',');
        *cursor = end ? end + 1 : NULL;
        if (end) {
            *end = 0;
        }
    }
    return s;
}

static int digit(const char *s)
{
    return s && s[0] >= '0' && s[0] <= '9' && !s[1] ? s[0] - '0' : -1;
}

#if defined(CONFIG_APP_NETWORKING)
/** @brief Accept only four decimal octets and a unicast host address. */
static uint32_t dns_ipv4(const char *s)
{
    uint32_t address = 0;
    uint8_t *bytes = (uint8_t *)&address;

    for (int i = 0; i < 4; ++i) {
        unsigned int value = 0;
        unsigned int digits = 0;

        while (*s >= '0' && *s <= '9') {
            value = value * 10U + (*s++ - '0');
            if (++digits > 3 || value > 255) {
                return 0;
            }
        }
        if (!digits || *s != (i == 3 ? 0 : '.')) {
            return 0;
        }
        bytes[i] = (uint8_t)value;
        ++s;
    }
    return bytes[0] && bytes[0] != 127 && bytes[0] < 224 ? address : 0;
}

/** @brief Read primary and secondary IPv4 DNS after the local address and gateway. */
static void parse_context_dns(char *fields)
{
    if (!token(&fields) || !token(&fields)) {
        return;
    }
    for (int i = 0; i < 2; ++i) {
        const char *s = token(&fields);
        uint32_t address = s ? dns_ipv4(s) : 0;

        if (address && address != reply.dns[0]) {
            reply.dns[reply.dns[0] ? 1 : 0] = address;
        }
    }
}
#endif

static void parse_line(char *line)
{
    if (!reply.listening || reply.result) {
        return;
    }
    if (reply.raw && reply.raw->callback) {
        reply.raw->callback((const uint8_t *)line, strlen(line), reply.raw->context);
        reply.raw->callback((const uint8_t *)"\r\n", 2, reply.raw->context);
    }
    if (!strcmp(line, "OK")) {
        reply.result = 1;
        return;
    }
    if (!strcmp(line, "ERROR") || !strncmp(line, "+CME ERROR:", 11) || !strncmp(line, "+CMS ERROR:", 11) || !strcmp(line, "NO CARRIER") || !strcmp(line, "BUSY")) {
        if (!strcmp(line, "+CME ERROR: 10") || strstr(line, "SIM not inserted")) {
            reply.sim = SIM_ABSENT;
        } else if (!strcmp(line, "+CME ERROR: 14") || strstr(line, "SIM busy")) {
            reply.sim = SIM_WAIT;
        }
        reply.result = -EIO;
        return;
    }
    char *fields = strchr(line, ':');

    if (!fields || reply.raw) {
        return;
    }
    *fields++ = 0;
    char *first = token(&fields);
    char *second = token(&fields);
    char *third = token(&fields);

    if (!first) {
        return;
    }
#if defined(CONFIG_APP_NETWORKING)
    if (reply.read_dns && !strcmp(line, "+CGCONTRDP") && digit(first) == 1 &&
        second && third && !reply.dns[0]) {
        parse_context_dns(fields);
        return;
    }
#endif
    if (!strcmp(line, "+CPIN")) {
        reply.sim = !strcmp(first, "READY") ? DATA_READY :
                    (strstr(first, "PIN") || strstr(first, "PUK")) ? SIM_LOCKED : SIM_WAIT;
    } else if (reply.registration_prefix && !strcmp(line, reply.registration_prefix) && digit(first) >= 0 && digit(second) >= 0) {
        reply.registration = digit(second);
    } else if (!strcmp(line, "#ECM") && digit(first) == 0) {
        reply.ecm = digit(second);
    } else if (!strcmp(line, "+CGDCONT") && digit(first) == 1) {
        reply.cid = true;
        reply.malformed = !second || !third;
        reply.matching = !reply.malformed && (!strcmp(second, "IP") || !strcmp(second, "IPV4V6")) && !strcmp(third, profile.apn);
    } else if (!strcmp(line, "#PDPAUTH") && digit(first) == 1) {
        reply.auth = digit(second);
        reply.user_matches = third && !strcmp(third, profile.username);
    }
}

/** @brief Frame fragmented input. Discard a whole oversized line. */
static void receive(const uint8_t *bytes, size_t size, void *context)
{
    ARG_UNUSED(context);
    for (size_t i = 0; i < size; ++i) {
        if (bytes[i] == '\r' || bytes[i] == '\n') {
            if (reply.length && !reply.overflow) {
                reply.line[reply.length] = 0;
                parse_line(reply.line);
            }
            reply.length = 0;
            if (reply.overflow && reply.listening && !reply.raw) {
                reply.malformed = true;
            }
            reply.overflow = false;
        } else if (reply.length < sizeof(reply.line) - 1 && bytes[i]) {
            reply.line[reply.length++] = bytes[i];
        } else {
            reply.overflow = true;
        }
    }
}

/** @brief Serialize complete AT transactions, including the final response. */
static int exchange(const char *cmd, int timeout_ms, struct request *raw)
{
    if (!raw && atomic_get(&revision) != snapshot) {
        return -ECANCELED;
    }
    memset(&reply, 0, sizeof(reply));
    reply.registration = reply.ecm = reply.auth = -1;
    reply.raw = raw;
    reply.read_dns = !raw && !strcmp(cmd, "AT+CGCONTRDP=1");
    if (!strcmp(cmd, "AT+CEREG?")) {
        reply.registration_prefix = "+CEREG";
    } else if (!strcmp(cmd, "AT+CGREG?")) {
        reply.registration_prefix = "+CGREG";
    }
    int ret = at_client_send(cmd, receive, NULL);

    if (ret) {
        return ret;
    }
    reply.listening = true;
    int64_t until = k_uptime_get() + timeout_ms;

    while (at_client_is_ready() && !reply.result) {
        progress_feed(modem_watch);
        int64_t left = until - k_uptime_get();

        if (left <= 0) {
            break;
        }
        at_client_process_rx(K_MSEC(left));
    }
    reply.listening = false;
    reply.raw = NULL;
    if (!at_client_is_ready()) {
        return -ENOTCONN;
    }
    if (!reply.result) {
        resync = true;
        if (!reply.read_dns) {
            initialized = false;
        }
        return -ETIMEDOUT;
    }
    return reply.result > 0 ? 0 : reply.result;
}

static int query(const char *cmd)
{
    return exchange(cmd, 3000, NULL);
}

static bool registered(void)
{
    return reply.registration == 1 || reply.registration == 5;
}

static int check_network(void)
{
    int ret = query("AT+CPIN?");

    if (ret || reply.sim != DATA_READY) {
        auth_applied = false;
        transition(reply.sim == SIM_ABSENT ? SIM_ABSENT : reply.sim == SIM_LOCKED ? SIM_LOCKED : SIM_WAIT);
        return -EAGAIN;
    }
    ret = query("AT+CEREG?");
    if (!ret && registered()) {
        return 0;
    }
    if ((ret == 0 || ret == -EIO) && !query("AT+CGREG?") && registered()) {
        return 0;
    }
    transition(REGISTERING);
    return -EAGAIN;
}

static int ecm_status(void)
{
    int ret = query("AT#ECM?");

    if (ret) {
        return ret;
    }
    return reply.ecm == 0 || reply.ecm == 1 ? reply.ecm : -EBADMSG;
}

/** @brief Reconcile CID 1 only. Do not touch IMS or emergency profiles. */
static int reconcile(void)
{
    char command[192];
    int mode = !strcmp(profile.authentication, "pap") ? 1 : !strcmp(profile.authentication, "chap") ? 2 : 0;
    int ret;

    if (!initialized) {
        transition(PROBING);
        if (query("AT") || query("ATE0") || query("AT+CMEE=1")) {
            return -EIO;
        }
        initialized = true;
    }
    if (!profile.enabled) {
        ret = ecm_status();
        if (ret < 0 || (ret == 1 && exchange("AT#ECMD=0", 30000, NULL))) {
            return -EIO;
        }
        transition(DISABLED);
        return 0;
    }
    if (mode && (!profile.username[0] || !profile.password[0] || strpbrk(profile.username, "\"\\") || strpbrk(profile.password, "\"\\"))) {
        transition(PROFILE_ERROR);
        return -EINVAL;
    }
    if (check_network()) {
        return -EAGAIN;
    }
    if (atomic_get(&state) != ACTIVE) {
        transition(PROFILE);
    }
    if (query("AT+CGDCONT?")) {
        LOG_WRN("CGDCONT read failed");
        return -EIO;
    }
    if (reply.malformed) {
        LOG_WRN("Malformed CID 1 response");
        return -EBADMSG;
    }
    bool change_apn = !reply.cid || !reply.matching;

    if (query("AT#PDPAUTH?")) {
        LOG_WRN("PDPAUTH read failed");
        return -EIO;
    }
    if (reply.auth < 0 && !change_apn) {
        LOG_WRN("Missing CID 1 authentication status");
        return -EBADMSG;
    }
    bool change_auth = reply.auth != mode || (mode && (!auth_applied || !reply.user_matches));
    int active = ecm_status();

    if (active < 0) {
        return active;
    }
    if (change_apn || change_auth) {
        transition(PROFILE);
        if (active && exchange("AT#ECMD=0", 30000, NULL)) {
            return -EIO;
        }
        active = 0;
        if (change_apn) {
            snprintf(command, sizeof(command), "AT+CGDCONT=1,\"IP\",\"%s\"", profile.apn);
            if (query(command) || query("AT+CGDCONT?") || !reply.matching) {
                return -EIO;
            }
        }
        if (change_auth || mode) {
            if (mode) {
                snprintf(command, sizeof(command), "AT#PDPAUTH=1,%d,\"%s\",\"%s\"", mode, profile.username, profile.password);
            } else {
                strcpy(command, "AT#PDPAUTH=1,0");
            }
            ret = query(command);
            memset(command, 0, sizeof(command));
            if (ret || query("AT#PDPAUTH?") || reply.auth != mode || (mode && !reply.user_matches)) {
                return -EIO;
            }
            auth_applied = true;
        }
        if (check_network()) {
            return -EAGAIN;
        }
    }
    if (!active) {
        transition(DATA_READY);
        transition(STARTING);
        if (exchange("AT#ECM=1,0", 60000, NULL) || ecm_status() != 1) {
            return -EIO;
        }
    }
    if (snapshot != atomic_get(&revision) || !at_client_is_ready()) {
        return -ECANCELED;
    }
#if defined(CONFIG_APP_NETWORKING)
    /* Prefer the active context over the modem's DHCP DNS proxy. Retry missing
     * data at the next health check without tearing down a usable ECM link.
     */
    if (!session_dns[0]) {
        int dns_rc = query("AT+CGCONTRDP=1");

        if (snapshot != atomic_get(&revision) || !at_client_is_ready()) {
            return -ECANCELED;
        }
        if (!dns_rc && !reply.malformed && reply.dns[0]) {
            k_mutex_lock(&modem_session_lock, K_FOREVER);
            memcpy(session_dns, reply.dns, sizeof(session_dns));
            k_mutex_unlock(&modem_session_lock);
            if (atomic_get(&state) == ACTIVE) {
                network_manager_refresh();
            }
        }
    }
#endif
    transition(ACTIVE);
    return 0;
}

/** @brief Run until USB closure. The same thread handles manual requests. */
static void run_session(void)
{
    int64_t due = 0;
    unsigned int failures = 0;
    struct network_config policy;
    struct request job;

    initialized = auth_applied = resync = false;
    snapshot = atomic_get(&revision);
    transition(PROBING);
    while (at_client_is_ready()) {
        progress_feed(modem_watch);
        if (resync) {
            /* Discard late terminal lines before probing the channel again. */
            int64_t until = k_uptime_get() + 1000;

            while (at_client_is_ready() && k_uptime_get() < until) {
                at_client_process_rx(K_MSEC(100));
            }
            resync = false;
            continue;
        }
        if (snapshot != atomic_get(&revision)) {
            due = 0;
            failures = 0;
        }
        if (k_uptime_get() >= due) {
            snapshot = atomic_get(&revision);
            if (config_get(CONFIG_NETWORK_POLICY, &policy, sizeof(policy))) {
                transition(RETRY);
                due = k_uptime_get() + 5000;
                continue;
            }
            const struct cellular_config *next = &policy.cellular;

            if (strcmp(next->authentication, profile.authentication) || strcmp(next->username, profile.username) || strcmp(next->password, profile.password) || strcmp(next->apn, profile.apn)) {
                auth_applied = false;
            }
            profile = *next;
            int ret = reconcile();
            int delay = 30000;

            if (!at_client_is_ready()) {
                break;
            }
            if (ret == -ECANCELED || snapshot != atomic_get(&revision)) {
                due = 0;
                continue;
            }
            if (ret == -EAGAIN) {
                delay = atomic_get(&state) == REGISTERING || atomic_get(&state) == SIM_WAIT ? 5000 : 30000;
            } else if (ret == -EINVAL) {
                delay = 60000;
            } else if (ret) {
                LOG_WRN("Modem check failed in %s (%d)", modem_manager_status(), ret);
                transition(RETRY);
                delay = ++failures <= 3 ? 1500 : 30000;
            } else {
                failures = 0;
            }
            due = k_uptime_get() + delay;
        }
        k_mutex_lock(&modem_session_lock, K_FOREVER);
        bool run = pending && !resync;

        if (run) {
            job = manual;
            pending = false;
        }
        k_mutex_unlock(&modem_session_lock);
        if (run) {
            int ret = exchange(job.command, 60000, &job);

            if (ret && ret != -EIO) {
                LOG_WRN("Manual transaction failed (%d)", ret);
            }
            if (resync || (strchr(job.command, '=') &&
                           strcmp(job.command, "AT+CGPADDR=1") &&
                           strcmp(job.command, "AT+CGCONTRDP=1"))) {
                auth_applied = false;
                due = 0;
            }
            continue;
        }
        if (resync) {
            continue;
        }
        int64_t left = due - k_uptime_get();

        if (left > 0) {
            at_client_process_rx(K_MSEC(left));
        }
    }
    k_mutex_lock(&modem_session_lock, K_FOREVER);
    pending = false;
    k_mutex_unlock(&modem_session_lock);
    transition(OFFLINE);
}

/** @brief Initialize the controller once. A modem unplug never resets the host. */
static void modem_worker(void *p1, void *p2, void *p3)
{
    const struct device *dev;
    struct modem_pipe *pipe;
    int ret;

    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);

    while ((dev = device_get_binding(MODEM_UART_NAME)) == NULL || !device_is_ready(dev) || !device_is_ready(host_ctx.dev)) {
        LOG_WRN("Waiting for USB controller or Vendor Serial device");
        k_sleep(K_SECONDS(30));
    }

    while ((pipe = init_modem_pipe(dev)) == NULL) {
        LOG_WRN("Modem UART backend unavailable");
        k_sleep(K_SECONDS(30));
    }

    while ((ret = usbh_init(&host_ctx)) < 0 && ret != -EALREADY) {
        LOG_WRN("USB Host init failed: %d", ret);
        k_sleep(K_SECONDS(30));
    }

    while ((ret = usbh_enable(&host_ctx)) < 0 && ret != -EALREADY) {
        LOG_WRN("USB Host enable failed: %d", ret);
        k_sleep(K_MSEC(MODEM_RETRY_MS));
    }

    LOG_INF("Waiting for USB AT interface");
    for (;;) {
        ret = usbh_vs_wait_ready(dev);
        if (ret != 0) {
            k_sleep(K_MSEC(MODEM_RETRY_MS));
            continue;
        }

        /* The async UART backend publishes OPENED before open returns.
         * Serialize backend state reset with the previous session's TX.
         */
        k_mutex_lock(&modem_session_lock, K_FOREVER);
        ret = modem_pipe_open_async(pipe);
        k_mutex_unlock(&modem_session_lock);

        if (ret < 0 || !at_client_is_ready()) {
            if (ret < 0 && ret != -ENOTCONN) {
                LOG_WRN("Modem pipe open failed: %d", ret);
            }
            k_sleep(K_MSEC(MODEM_RETRY_MS));
            continue;
        }

        LOG_INF("Modem pipe opened");
        modem_watch = progress_start();
        run_session();
        progress_stop(modem_watch);
        modem_watch = -1;
        LOG_INF("Modem pipe closed");
        /* RX can stop without physical removal. Bound retry frequency
         * even if the same endpoint repeatedly fails after opening.
         */
        k_sleep(K_MSEC(MODEM_RETRY_MS));
    }
}

int modem_manager_init(void)
{
    if (!atomic_cas(&started, 0, 1)) {
        return 0;
    }

    k_thread_create(&modem_thread, modem_stack,
                    K_THREAD_STACK_SIZEOF(modem_stack), modem_worker,
                    NULL, NULL, NULL, K_PRIO_PREEMPT(MODEM_PRIORITY),
                    0, K_NO_WAIT);
    (void)k_thread_name_set(&modem_thread, "modem");

    return 0;
}

bool modem_manager_is_ready(void)
{
    return at_client_is_ready();
}

int modem_manager_send_at(const char *command, at_client_rx_cb_t callback, void *user_data)
{
    int ret;

    if (k_mutex_lock(&modem_session_lock, K_NO_WAIT) != 0) {
        return -EBUSY;
    }
    if (!command || !command[0] || strpbrk(command, "\r\n")) {
        ret = -EINVAL;
    } else if (strlen(command) >= sizeof(manual.command)) {
        ret = -EMSGSIZE;
    } else if (!at_client_is_ready()) {
        ret = -ENOTCONN;
    } else if (pending) {
        ret = -EBUSY;
    } else {
        strcpy(manual.command, command);
        manual.callback = callback;
        manual.context = user_data;
        pending = true;
        at_client_wake();
        ret = 0;
    }
    k_mutex_unlock(&modem_session_lock);
    return ret;
}
