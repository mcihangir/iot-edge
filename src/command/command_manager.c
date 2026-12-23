/**
 * SPDX-License-Identifier: Apache-2.0
 * @file command_manager.c
 * @brief Bounded JSON dispatcher with one worker and no transport dependencies.
 */
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include "command_manager.h"
#include "json_schema.h"
#include "io.h"
#ifdef CONFIG_APP_DFU_MANAGER
#include "dfu_manager.h"
#include "firmware_update.h"
#endif

LOG_MODULE_REGISTER(command_manager, CONFIG_APP_LOG_LEVEL);

struct command_frame {
    command_sink_t sink;
    uint32_t session;
    char json[COMMAND_MAX_BYTES + 1];
};

K_MSGQ_DEFINE(command_queue, sizeof(struct command_frame), 2, 4);

struct command_params {
    uint32_t channel;
    uint32_t value;
    char source[12];
    char url[192];
    char type[12];
};

struct command_request {
    uint32_t id;
    char cmd[32];
    struct command_params params;
    unsigned present;
};

/* Bit positions match the parameter descriptor order. */
enum { CHANNEL = 1, VALUE = 2, SOURCE = 4, URL = 8, TYPE = 16 };

static const struct json_obj_descr params_fields[] = {
    JSON_OBJ_DESCR_PRIM(struct command_params, channel, JSON_TOK_UINT),
    JSON_OBJ_DESCR_PRIM(struct command_params, value, JSON_TOK_UINT),
    JSON_OBJ_DESCR_PRIM(struct command_params, source, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct command_params, url, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_PRIM(struct command_params, type, JSON_TOK_STRING_BUF),
};

static const struct json_obj_descr request_fields[] = {
    JSON_OBJ_DESCR_PRIM(struct command_request, id, JSON_TOK_UINT),
    JSON_OBJ_DESCR_PRIM(struct command_request, cmd, JSON_TOK_STRING_BUF),
    JSON_OBJ_DESCR_OBJECT(struct command_request, params, params_fields),
};

static const struct json_schema request_schema = { request_fields, ARRAY_SIZE(request_fields) };

/** @brief Skip exactly the four JSON whitespace characters. */
static const char *skip_ws(const char *s)
{
    while (*s == ' ' || *s == '\r' || *s == '\n' || *s == '\t') {
        s++;
    }
    return s;
}

/** @brief Check the restricted ASCII string form used for keys, names and URLs. */
static const char *string_end(const char *s)
{
    if (*s != '"') {
        return NULL;
    }
    for (s++; *s != '"'; s++) {
        if (*s < 32 || *s > 126 || *s == '\\') {
            return NULL;
        }
    }
    return s;
}

/** @brief Reject signs, leading zeros, fractions and overflow before conversion. */
static const char *uint_end(const char *s)
{
    uint32_t n = 0;

    if (*s == '0') {
        return s + 1;
    }
    if (*s < '1' || *s > '9') {
        return NULL;
    }
    while (*s >= '0' && *s <= '9') {
        unsigned digit = *s++ - '0';

        if (n > (UINT32_MAX - digit) / 10U) {
            return NULL;
        }
        n = n * 10U + digit;
    }
    return s;
}

/**
 * @brief Check object shape and capture nested presence bits before json_decode.
 * The descriptor tree has two fixed levels. Never skip unknown or repeated keys
 * on a control path, or mistake an absent value for an explicit zero.
 */
static const char *check_object(const char *s, const struct json_obj_descr *fields, size_t count, unsigned *seen, unsigned *nested)
{
    if (*s != '{') {
        return NULL;
    }
    s = skip_ws(s + 1);
    if (*s == '}') {
        return s + 1;
    }
    for (;;) {
        const char *end = string_end(s);
        size_t i;

        if (!end) {
            return NULL;
        }
        size_t len = (size_t)(end - s - 1);
        for (i = 0; i < count; i++) {
            if (strlen(fields[i].field_name) == len && !memcmp(s + 1, fields[i].field_name, len)) {
                break;
            }
        }
        if (i == count || (*seen & (1U << i))) {
            return NULL;
        }
        *seen |= 1U << i;
        s = skip_ws(end + 1);
        if (*s != ':') {
            return NULL;
        }
        s = skip_ws(s + 1);
        if (fields[i].type == JSON_TOK_UINT) {
            s = uint_end(s);
        } else if (fields[i].type == JSON_TOK_STRING_BUF) {
            end = string_end(s);
            if (!end || (size_t)(end - s - 1) >= fields[i].field.size) {
                return NULL;
            }
            s = end + 1;
        } else if (nested) {
            s = check_object(s, params_fields, ARRAY_SIZE(params_fields), nested, NULL);
        } else {
            return NULL;
        }
        if (!s) {
            return NULL;
        }
        s = skip_ws(s);
        if (*s == '}') {
            return s + 1;
        }
        if (*s != ',') {
            return NULL;
        }
        s = skip_ws(s + 1);
    }
}

struct command_entry {
    const char *name;
    int (*handler)(const struct command_request *, struct command_reply *);
};

/** @brief Validate the wire format and let application I/O resolve the channel. */
static int set_io(const struct command_request *req, struct command_reply *reply)
{
    ARG_UNUSED(reply);
    if (req->present != (CHANNEL | VALUE) || req->params.value > 1) {
        return -EINVAL;
    }
    return io_set(req->params.channel, req->params.value != 0);
}

#ifdef CONFIG_APP_DFU_MANAGER
/* Written only after acquiring the DFU reservation, valid until release. */
static command_sink_t update_sink;

/** @brief Format asynchronous events without retaining the caller's frame. */
static void update_status(const struct update_event *ev)
{
    struct command_reply reply = { .session = ev->session, .snapshot = true };
    int n = snprintf(reply.json, sizeof(reply.json),
                     "{\"id\":%u,\"cmd\":\"firmware.update\",\"status\":\"%s\",\"progress\":%u,\"result\":%d,\"%s\":%d}",
                     (unsigned)ev->id, ev->status, ev->progress, ev->result, ev->ftp ? "ftp" : "http", ev->protocol_code);
    if (n < 0 || (size_t)n >= sizeof(reply.json) || update_sink(&reply)) {
        LOG_WRN("Update snapshot dropped");
    }
}
#endif

/** @brief Never interpret a download request as permission to boot an old image. */
static int update_firmware(const struct command_request *req, struct command_reply *reply)
{
    ARG_UNUSED(reply);
    if (req->present == (TYPE | URL) && req->params.url[0]) {
#ifdef CONFIG_APP_DFU_MANAGER
        if (!strcmp(req->params.type, "full")) {
            return firmware_update_prepare(req->params.url, req->id, reply->session, update_status);
        }
#endif
        return -ENOTSUP;
    }
    if (req->present == URL && req->params.url[0]) {
        return -ENOTSUP;
    }
    if (req->present != SOURCE || strcmp(req->params.source, "slot1")) {
        return -EINVAL;
    }
#ifdef CONFIG_APP_DFU_MANAGER
    return dfu_manager_request_test();
#else
    return -ENOTSUP;
#endif
}

/** @brief Defer the reset until the transport reports local send success. */
static int request_reboot(const struct command_request *req, struct command_reply *reply)
{
    if (req->present) {
        return -EINVAL;
    }
#ifdef CONFIG_APP_DFU_MANAGER
    if (firmware_update_busy()) {
        return -EBUSY;
    }
    reply->after_send = dfu_manager_reboot;
    return 0;
#else
    ARG_UNUSED(reply);
    return -ENOTSUP;
#endif
}

static const struct command_entry commands[] = {
    { "io.set",          set_io },
    { "system.reboot",   request_reboot },
    { "firmware.update", update_firmware },
};

/** @brief Decode once and route only a complete, unambiguous request. */
static int dispatch(char *json, struct command_request *req, struct command_reply *reply)
{
    unsigned seen = 0;
    const char *end = check_object(skip_ws(json), request_fields, ARRAY_SIZE(request_fields), &seen, &req->present);

    if (!end || *skip_ws(end) || (seen & 3U) != 3U) {
        LOG_WRN("Command format rejected: fields=%u params=%u", seen, req->present);
        return -EBADMSG;
    }
    int64_t decoded = json_decode(&request_schema, json, strlen(json), req);

    if (decoded != (int64_t)seen || !req->cmd[0]) {
        LOG_WRN("Command decode failed: decoded=%d expected=%u", (int)decoded, seen);
        return -EBADMSG;
    }
    for (size_t i = 0; i < ARRAY_SIZE(commands); i++) {
        if (!strcmp(req->cmd, commands[i].name)) {
            return commands[i].handler(req, reply);
        }
    }
    return -ENOENT;
}

/** @brief Only validated, unescaped ASCII command names can enter a response. */
static void execute(struct command_frame *frame)
{
    struct command_request req = {0};
    struct command_reply reply = { .session = frame->session };
    int rc = dispatch(frame->json, &req, &reply);
    const char *extra = "";
    bool download = !rc && req.present == (TYPE | URL);

    if (rc == -EBADMSG) {
        req.id = 0;
        req.cmd[0] = 0;
        extra = ",\"error\":\"Invalid request\"";
    } else if (rc == -EINVAL) {
        extra = ",\"error\":\"Invalid parameters\"";
    } else if (rc == -ENOENT) {
        extra = ",\"error\":\"Unknown command\"";
    } else if (rc == -ENOTSUP) {
        extra = ",\"error\":\"Not supported\"";
    } else if (rc == -EBUSY) {
        extra = ",\"error\":\"Busy\"";
    } else if (rc) {
        extra = ",\"error\":\"Operation failed\"";
    } else if (reply.after_send || download) {
        extra = ",\"status\":\"accepted\"";
    }
    LOG_INF("Command id=%u cmd=%s result=%d", (unsigned)req.id, req.cmd, rc);
    int n = snprintf(reply.json, sizeof(reply.json), "{\"id\":%u,\"cmd\":\"%s\",\"result\":%d%s}",
                     (unsigned)req.id, req.cmd, rc, extra);

    bool queued = n >= 0 && (size_t)n < sizeof(reply.json) && !frame->sink(&reply);
#ifdef CONFIG_APP_DFU_MANAGER
    if (download) {
        update_sink = frame->sink;
        firmware_update_start(queued);
    }
#endif
    if (!queued) {
        LOG_WRN("Command response dropped");
    }
}

int command_manager_submit(const void *data, size_t len, uint32_t session, command_sink_t sink)
{
    struct command_frame frame = { .sink = sink, .session = session };

    if (!data || !len || !sink) {
        return -EINVAL;
    }
    if (len > COMMAND_MAX_BYTES) {
        return -EMSGSIZE;
    }
    if (memchr(data, 0, len)) {
        return -EINVAL;
    }
    memcpy(frame.json, data, len);
    return k_msgq_put(&command_queue, &frame, K_NO_WAIT);
}

/** @brief Serialize dispatch outside MQTT callbacks and the system workqueue. */
static void command_thread(void *a, void *b, void *c)
{
    struct command_frame frame;

    ARG_UNUSED(a);
    ARG_UNUSED(b);
    ARG_UNUSED(c);
    LOG_INF("JSON command worker ready (io)");
    while (true) {
        if (!k_msgq_get(&command_queue, &frame, K_FOREVER)) {
            execute(&frame);
        }
    }
}

K_THREAD_DEFINE(command_tid, 3072, command_thread, NULL, NULL, NULL, 8, 0, 0);
