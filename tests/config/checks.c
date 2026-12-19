/* SPDX-License-Identifier: Apache-2.0 */
#include "host.h"
#include "config_manager.c"
#include "shell.inc"
#include "http.inc"

static char records[CONFIG_ID_COUNT][CONFIG_STORAGE_JSON_SIZE];
static int writes;
static bool fail;
int config_storage_init(void) { return 0; }
int config_storage_load(char *buffer, size_t size, config_storage_load_cb apply)
{
    for (int i = 0; i < CONFIG_ID_COUNT; ++i) {
        if (!records[i][0]) continue;
        assert(strlen(records[i]) < size);
        strcpy(buffer, records[i]);
        assert(!apply(config_find_by_id(i)->name, buffer, strlen(buffer)));
    }
    return 0;
}
int config_storage_save(const char *name, const char *json, size_t length)
{
    if (fail) return -EIO;
    assert(length < sizeof(records[0]));
    strcpy(records[config_find_by_name(name)->id], json);
    ++writes;
    return 0;
}

static int put(const char *name, const char *body)
{
    char buf[1024];
    struct http_config_resource r = {name, buf, sizeof(buf), 0, false};
    struct http_response_ctx response = {0};
    size_t n = strlen(body);
    struct http_request_ctx first = {body, n/2}, last = {body+n/2, n-n/2};
    assert(!http_config_put_handler(&r, MORE, &first, &response) && !response.final_chunk);
    assert(!http_config_put_handler(&r, HTTP_SERVER_REQUEST_DATA_FINAL, &last, &response));
    assert(!r.request_len && !r.overflow && response.final_chunk);
    return response.status;
}

static void check_public(char *name, char *field)
{
    char buf[1024];
    struct http_config_resource r = {name, buf, sizeof(buf), 0, false};
    struct http_response_ctx response = {0};
    assert(!http_config_get_handler(&r, HTTP_SERVER_REQUEST_DATA_FINAL, &response));
    assert(response.body_len && strstr(buf, PASSWORD_MASK) && !strstr(buf, "secret"));
    int before = writes;
    assert(put(name, buf) == 204 && before == writes);
    struct shell sh = {0};
    char *args[] = {"get", name, field, "secret-new"};
    assert(!cmd_config_get(&sh, 3, args) && !strcmp(sh.output, PASSWORD_MASK));
    assert(!cmd_config_get(&sh, 2, args) && !strstr(sh.output, "secret"));
    assert(!cmd_config_set(&sh, 4, args) && !strstr(sh.output, "secret"));
    assert(config_set_field(name, field, PASSWORD_MASK) == -EINVAL);
    assert(!config_set_field(name, field, ""));
    assert(!config_get_field(name, field, buf, sizeof(buf)) && !buf[0]);
}

int main(void)
{
    strcpy(records[CONFIG_NETWORK_POLICY], "{\"wifi\":{\"enabled\":true,\"priority\":7},\"cellular\":{\"apn\":\"lab\"}}");
    strcpy(records[CONFIG_MQTT_CLIENT], "{\"host\":\"lab.example\"}");
    strcpy(records[CONFIG_FTP_CLIENT], "{\"username\":\"lab\"}");
    assert(!config_init());
    struct network_config copy;
    mock_busy=1;
    assert(config_try_get(CONFIG_NETWORK_POLICY,&copy,sizeof(copy))==-EAGAIN);
    mock_busy=0;
    assert(!config_try_get(CONFIG_NETWORK_POLICY,&copy,sizeof(copy)));
    struct network_config *n = &runtime_config.network;
    assert(n->wifi.enabled && n->wifi.priority == 7 && !strcmp(n->wifi.security, "wpa2_psk"));
    assert(!strcmp(n->cellular.apn, "lab") && !strcmp(runtime_config.mqtt_client.host, "lab.example"));
    assert(!strcmp(runtime_config.ftp_client.username, "lab") && !writes);
    assert(put("network", "{\"wifi\":{\"password\":\"short\"}}") == 400);
    assert(put("network", "{\"wifi\":{\"security\":\"invalid\"}}") == 400);
    assert(put("network", "{\"wifi\":{\"priority\":1}}") == 400);
    assert(put("network", "{\"wifi\":{\"ssid\":\"lab\",\"password\":\"secret-wifi\"},\"cellular\":{\"password\":\"secret-cell\"}}") == 204);
    assert(put("network", "{\"wifi\":{\"security\":\"open\"}}") == 400);
    assert(put("mqtt_client", "{\"password\":\"secret-mqtt\"}") == 400);
    assert(put("mqtt_client", "{\"username\":\"demo\",\"password\":\"secret-mqtt\"}") == 204);
    assert(put("ftp_client", "{\"password\":\"secret-ftp\"}") == 204);
    assert(writes == 3 && config_wait_changed(CONFIG_MQTT_CLIENT, 0));
    fail = true;
    assert(put("mqtt_client", "{\"password\":\"changed\"}") == 500);
    assert(!config_wait_changed(CONFIG_MQTT_CLIENT, 0));
    assert(!strcmp(runtime_config.mqtt_client.password, "secret-mqtt"));
    fail = false;
    assert(!config_init());
    assert(!strcmp(n->wifi.password, "secret-wifi") && !strcmp(n->cellular.password, "secret-cell"));
    assert(!strcmp(runtime_config.mqtt_client.password, "secret-mqtt"));
    assert(!strcmp(runtime_config.ftp_client.password, "secret-ftp"));
    struct shell sh = {0};
    assert(!cmd_config_show(&sh, 1, NULL) && !strstr(sh.output, "secret"));
    check_public("network", "wifi.password");
    assert(!strcmp(n->cellular.password, "secret-cell"));
    check_public("network", "cellular.password");
    check_public("mqtt_client", "password");
    check_public("ftp_client", "password");
    assert(!config_init() && !n->wifi.password[0] && !n->cellular.password[0]);
    assert(!runtime_config.mqtt_client.password[0] && !runtime_config.ftp_client.password[0]);
    assert(put("network", "{\"wifi\":{\"security\":\"open\"}}") == 204);
    assert(put("network", "{\"wifi\":{\"security\":\"wpa3_sae\"}}") == 204);
    char large[1025];
    memset(large, 'z', 1024);
    large[1024] = 0;
    assert(put("network", large) == 413);
    large[64] = 0;
    assert(config_set_field("network", "wifi.password", large) == -ENOSPC);
    large[63] = 0;
    assert(!config_set_field("network", "wifi.password", large));
    assert(!config_set_field("network", "cellular.password", large));
    assert(!config_set_field("network", "cellular.username", large));
    assert(!config_set_field("mqtt_client", "username", large));
    assert(!config_set_field("mqtt_client", "password", large));
    assert(!config_set_field("ftp_client", "password", large));
    assert(config_set_field("network", "wifi.ssid", large) == -ENOSPC);
    large[32] = 0;
    assert(!config_set_field("network", "wifi.ssid", large));
    assert(!config_init() && strlen(n->wifi.ssid) == 32 && strlen(n->wifi.password) == 63);
    puts("PASS legacy overlay, persistence, rollback, limits, validation, Shell and fragmented HTTP GET/PUT masking");
}
