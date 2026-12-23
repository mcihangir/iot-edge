/* SPDX-License-Identifier: Apache-2.0 */
/* Single-threaded test doubles. The codec models the application's fixed fields. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#define CONFIG_APP_CONFIG_RUNTIME 1
#define CONFIG_APP_CONFIG_PERSISTENT 1
#define ARRAY_SIZE(a) (sizeof(a)/sizeof((a)[0]))
#define BIT(n) (1U << (n))
#define BIT64_MASK(n) ((1ULL << (n))-1)
#define BUILD_ASSERT _Static_assert
#define LOG_MODULE_REGISTER(...)
#define LOG_INF(...)
#define LOG_ERR(...)
#define LOG_WRN(...)
#define ARG_UNUSED(x) (void)(x)
#define K_MUTEX_DEFINE(x)
#define K_NO_WAIT 0
#define K_FOREVER -1
static int mock_busy;
static int mock_lock(int timeout) { return timeout==K_NO_WAIT && mock_busy ? -EBUSY : 0; }
#define k_mutex_lock(m,t) mock_lock(t)
#define k_mutex_unlock(...)
#define K_EVENT_DEFINE(x) static unsigned x
#define k_event_post(p,b) (*(p) |= (b))
typedef int k_timeout_t;
static unsigned k_event_wait_safe(unsigned *p, unsigned bits, bool reset, int timeout)
{
    (void)reset;
    (void)timeout;
    unsigned result = *p & bits;
    *p &= ~bits;
    return result;
}
enum { JSON_TOK_OBJECT_START, JSON_TOK_TRUE, JSON_TOK_FALSE, JSON_TOK_NUMBER, JSON_TOK_UINT, JSON_TOK_STRING_BUF };
struct json_obj_descr {
    const char *field_name;
    size_t offset;
    int type;
    struct { size_t size; } field;
    struct { const struct json_obj_descr *sub_descr; size_t sub_descr_len; } object;
};
#define JSON_OBJ_DESCR_PRIM(t,k,v) {#k, offsetof(t,k), v, {sizeof(((t *)0)->k)}, {NULL,0}}
#define JSON_OBJ_DESCR_OBJECT(t,k,d) {#k, offsetof(t,k), JSON_TOK_OBJECT_START, {0}, {d, ARRAY_SIZE(d)}}
#include "config_types.h"
#include "json_schema.h"
#include "descriptors.inc"

/* Use the shared json-c library even on hosts without the development headers. */
typedef struct json_object obj;
extern obj *json_tokener_parse(const char *);
extern obj *json_object_new_object(void);
extern obj *json_object_new_boolean(int);
extern obj *json_object_new_int(int);
extern obj *json_object_new_string(const char *);
extern int json_object_object_add(obj *, const char *, obj *);
extern obj *json_object_object_get(const obj *, const char *);
extern int json_object_get_int(const obj *);
extern int64_t json_object_get_int64(const obj *);
extern int json_object_get_boolean(const obj *);
extern const char *json_object_get_string(obj *);
extern int json_object_put(obj *);
extern const char *json_object_to_json_string_ext(obj *, int);

static int64_t transfer(const struct json_obj_descr *fields, size_t n, uint8_t *base, obj *root, bool write)
{
    int64_t bits = 0;
    for (size_t i = 0; i < n; i++) {
        const struct json_obj_descr *f = &fields[i];
        void *p = base + f->offset;
        obj *v = write ? NULL : json_object_object_get(root, f->field_name);
        if (!write && !v) continue;
        bits |= BIT(i);
        if (f->type == JSON_TOK_OBJECT_START) {
            if (write) v = json_object_new_object();
            if (transfer(f->object.sub_descr, f->object.sub_descr_len, p, v, write) < 0) return -EINVAL;
        } else if (!write && f->type == JSON_TOK_UINT) {
            *(uint32_t *)p = (uint32_t)json_object_get_int64(v);
        } else if (f->type == JSON_TOK_NUMBER) {
            if (write) v = json_object_new_int(*(int32_t *)p);
            else *(int32_t *)p = json_object_get_int(v);
        } else if (f->type == JSON_TOK_TRUE) {
            if (write) v = json_object_new_boolean(*(bool *)p);
            else *(bool *)p = json_object_get_boolean(v);
        } else if (write) {
            v = json_object_new_string(p);
        } else {
            const char *s = json_object_get_string(v);
            if (strlen(s) >= f->field.size) return -ENOSPC;
            strcpy(p, s);
        }
        if (write) json_object_object_add(root, f->field_name, v);
    }
    return bits;
}
int json_encode(const struct json_schema *schema, const void *data, char *buf, size_t size)
{
    obj *root = json_object_new_object();
    transfer(schema->fields, schema->field_count, (uint8_t *)data, root, true);
    int n = snprintf(buf, size, "%s", json_object_to_json_string_ext(root, 0));
    json_object_put(root);
    return (size_t)n >= size ? -ENOSPC : n;
}
int64_t json_decode(const struct json_schema *schema, char *buf, size_t len, void *data)
{
    assert(len == strlen(buf));
    obj *root = json_tokener_parse(buf);
    if (!root) return -EINVAL;
    int64_t bits = transfer(schema->fields, schema->field_count, data, root, false);
    json_object_put(root);
    return bits;
}
enum http_transaction_status { MORE, HTTP_SERVER_REQUEST_DATA_FINAL };
enum { HTTP_400_BAD_REQUEST=400, HTTP_413_PAYLOAD_TOO_LARGE=413, HTTP_404_NOT_FOUND=404,
       HTTP_500_INTERNAL_SERVER_ERROR=500, HTTP_204_NO_CONTENT=204 };
struct http_request_ctx { const void *data; size_t data_len; };
struct http_response_ctx { const uint8_t *body; size_t body_len; int status; bool final_chunk; };
struct shell { char output[4096]; };
#define shell_print(sh,...) do { char *b=((struct shell *)(sh))->output; snprintf(b+strlen(b),4096-strlen(b),__VA_ARGS__); } while (0)
#define shell_error shell_print
