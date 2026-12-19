/* SPDX-License-Identifier: Apache-2.0 */
/* Real socketpair for final bytes plus close. Zephyr callbacks and time are simulated. */
#include <assert.h>
#include <errno.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/socket.h>
#include <unistd.h>

#define LOG_INF(...) ((void)0)
#define LOG_ERR(...) ((void)0)
#define LOG_WRN(...) ((void)0)
#define LOG_DBG(...) ((void)0)
#define zsock_pollfd pollfd
#define ZSOCK_POLLIN POLLIN
#define ZSOCK_POLLERR POLLERR
#define ZSOCK_POLLHUP POLLHUP
#define ZSOCK_POLLNVAL POLLNVAL
enum { MQTT_EVT_CONNACK, MQTT_EVT_DISCONNECT, MQTT_EVT_SUBACK, MQTT_EVT_PUBLISH, MQTT_EVT_PINGRESP };
enum { MQTT_QOS_0_AT_MOST_ONCE = 0 };
struct mqtt_suback_param {
    uint16_t message_id;
    struct { uint8_t *data; uint32_t len; } return_codes;
};
struct mqtt_evt {
    int type, result;
    struct { struct { struct { struct { size_t len; } payload; } message; } publish; struct mqtt_suback_param suback; } param;
};
#include <string.h>
#include "config_types.h"
enum { MQTT_VERSION_3_1_1, MQTT_TRANSPORT_NON_SECURE };
struct mqtt_utf8 { const uint8_t *utf8; size_t size; };
struct mqtt_client {
    struct { struct { int sock; } tcp; int type; } transport;
    struct mqtt_utf8 client_id, *user_name, *password;
    void (*evt_cb)(struct mqtt_client *, const struct mqtt_evt *);
    int *broker, protocol_version, keepalive, clean_session;
    uint8_t *rx_buf, *tx_buf;
    size_t rx_buf_size, tx_buf_size;
};
static int broker;
static uint8_t rx_buffer[512], tx_buffer[512];
static void mqtt_client_init(struct mqtt_client *c) { memset(c, 0, sizeof(*c)); }
static struct mqtt_client client;
static int session_error, events, reads, polls, action;
static bool connected, valid, actual, transport_open;
static uint32_t session_generation;
static int prepared, aborted;
static void service_prepare_close(int fd, uint32_t gen)
{
    assert(fd == client.transport.tcp.sock && gen == session_generation && !aborted);
    ++prepared;
}
static int mqtt_abort(struct mqtt_client *c)
{
    assert(c == &client);
    ++aborted;
    return 0;
}
static int64_t now;
static uint8_t payload_buffer[256];
enum { ACCEPT, REJECT, IDLE, AGAIN, FAIL, LATE_REJECT, CANCEL };
static int mqtt_input(struct mqtt_client *c);
static int mqtt_connect(struct mqtt_client *c) { (void)c; return 0; }
static int fragment;
static int mqtt_read_publish_payload(struct mqtt_client *c, uint8_t *p, size_t n)
{
    assert(c == &client && n);
    if (fragment <= 0) {
        return fragment;
    }
    assert((size_t)fragment <= n);
    memset(p, 'x', fragment);
    return fragment;
}
static bool session_valid(void) { return valid; }
static int64_t k_uptime_get(void) { return now; }
static int zsock_poll(struct pollfd *fds, int n, int timeout)
{
    assert(n == 1 && ++polls <= 25);
    if (actual) {
        int rc = poll(fds, n, timeout);
        assert(rc == 1 && (fds->revents & POLLIN) && (fds->revents & POLLHUP));
        return rc;
    }
    if (events < 0) {
        errno = EINTR;
        return -1;
    }
    if (polls > 1 && (events & (POLLHUP | POLLERR))) {
        assert(timeout == 0);
    }
    if (action == CANCEL) {
        valid = false;
    }
    now += timeout;
    fds->revents = events;
    return events != 0;
}
#include "mqtt.inc"

static int mqtt_input(struct mqtt_client *c)
{
    ++reads;
    if (actual) {
        uint8_t packet[4];
        assert(recv(c->transport.tcp.sock, packet, 4, MSG_DONTWAIT) == 4);
        assert(packet[0] == 0x20 && packet[1] == 2 && packet[2] == 0 && packet[3] == 3);
        action = REJECT;
    }
    struct mqtt_evt event = { .type = MQTT_EVT_CONNACK };
    switch (action) {
    case LATE_REJECT:
        if (reads == 1) {
            event.type = MQTT_EVT_PINGRESP;
            mqtt_event_handler(c, &event);
            return 0;
        }
        /* fall through */
    case REJECT:
        event.result = 3;
        mqtt_event_handler(c, &event);
        event.type = MQTT_EVT_DISCONNECT;
        event.result = -ENOTCONN;
        mqtt_event_handler(c, &event);
        return -ENOTCONN;
    case ACCEPT:
        mqtt_event_handler(c, &event);
        action = AGAIN;
        return 0;
    case AGAIN: return -EAGAIN;
    case FAIL: return -ECONNRESET;
    default: return 0;
    }
}

static void setup(int flags, int operation)
{
    prepared = aborted = 0;
    transport_open = connected = actual = false;
    valid = true;
    now = reads = polls = session_error = 0;
    events = flags;
    action = operation;
}

int main(void)
{
    struct mqtt_client_config cfg = { .username = "demo", .password = "test-only" };

    client_prepare(&cfg);
    assert(client.user_name && client.user_name->size == 4);
    assert(!memcmp(client.user_name->utf8, "demo", 4));
    assert(client.password && client.password->size == 9);
    assert(!memcmp(client.password->utf8, "test-only", 9));
    cfg.password[0] = 0;
    client_prepare(&cfg);
    assert(client.user_name && !client.password);
    cfg.username[0] = 0;
    client_prepare(&cfg);
    assert(!client.user_name && !client.password);
    puts("PASS MQTT CONNECT setup with credentials, username only and anonymous reconnect");

    int fd[2];
    uint8_t rejection[] = { 0x20, 2, 0, 3 };

    for (int i = 0; i < 100; ++i) {
        setup(0, IDLE);
        assert(socketpair(AF_UNIX, SOCK_STREAM, 0, fd) == 0);
        actual = true;
        client.transport.tcp.sock = fd[0];
        assert(write(fd[1], rejection, sizeof(rejection)) == 4);
        assert(close(fd[1]) == 0);
        assert(client_connect() == -ECONNREFUSED && reads == 1 && !connected);
        client_abort();
        assert(!prepared && aborted == 1);
        assert(close(fd[0]) == 0);
        setup(POLLIN, ACCEPT);
        assert(client_connect() == 0 && connected && reads == 1);
        client_abort();
        assert(prepared == 1 && aborted == 1 && !connected && !transport_open);
    }
    puts("PASS 100 socketpair CONNACK rejection + close cycles and simulated reconnects");
    setup(POLLERR | POLLIN, REJECT);
    assert(client_connect() == -ECONNREFUSED && reads == 1);
    setup(POLLHUP | POLLIN, LATE_REJECT);
    assert(client_connect() == -ECONNREFUSED && reads == 2);
    setup(POLLHUP | POLLIN, ACCEPT);
    assert(client_connect() == -ENOTCONN);
    setup(POLLHUP | POLLIN, IDLE);
    assert(client_process(500) == -ENOTCONN && reads == MQTT_FINAL_INPUT_LIMIT);
    setup(POLLNVAL | POLLIN, ACCEPT);
    assert(client_process(500) == -EBADF && reads == 0);
    setup(POLLHUP, IDLE);
    assert(client_process(500) == -ENOTCONN && reads == 0);
    setup(POLLERR, IDLE);
    assert(client_process(500) == -ENOTCONN && reads == 0);
    setup(POLLIN, AGAIN);
    assert(client_process(500) == 0 && reads == 1);
    setup(POLLIN | POLLERR, FAIL);
    assert(client_process(500) == -ECONNRESET);
    setup(POLLIN, CANCEL);
    assert(client_connect() == -ECANCELED && reads == 0);
    client_abort();
    assert(prepared == 1 && aborted == 1 && !transport_open);
    setup(0, IDLE);
    client_abort();
    assert(!prepared && aborted == 1);
    puts("PASS close ordering, pre-CONNACK cancellation and closed descriptor guard");
    setup(-1, IDLE);
    assert(client_process(500) == -EINTR);
    setup(0, IDLE);
    assert(client_connect() == -ETIMEDOUT && now == MQTT_CONNECT_TIMEOUT_MS);
    setup(POLLIN, IDLE);
    client_prepare(&cfg);
    struct mqtt_evt msg = { .type = MQTT_EVT_PUBLISH };
    msg.param.publish.message.payload.len = 6;
    fragment = 2;
    mqtt_event_handler(&client, &msg);
    assert(payload_left == 4);
    fragment = -EAGAIN;
    assert(client_process(500) == 0 && payload_left == 4 && reads == 0);
    fragment = 4;
    assert(!client_process(500) && !payload_left && reads == 0);
    assert(strcmp((char *)payload_buffer, "xxxxxx") == 0);
    fragment = -EAGAIN;
    mqtt_event_handler(&client, &msg);
    events = 0;
    now = payload_deadline - 500;
    assert(client_process(500) == -ETIMEDOUT);
    client_prepare(&cfg);
    assert(!payload_left);
    msg.param.publish.message.payload.len = sizeof(payload_buffer);
    mqtt_event_handler(&client, &msg);
    assert(session_error == -EMSGSIZE);
    client_prepare(&cfg);
    uint8_t code = 0x80;
    struct mqtt_evt ack = { .type = MQTT_EVT_SUBACK, .param.suback = {1, {&code, 1}} };
    mqtt_event_handler(&client, &ack);
    assert(session_error == -EACCES && !subscribed);
    client_prepare(&cfg);
    code = 0;
    ack.param.suback.message_id = 2;
    mqtt_event_handler(&client, &ack);
    assert(session_error == -EACCES && !subscribed);
    client_prepare(&cfg);
    suback_deadline = now + 500;
    assert(client_process(500) == -ETIMEDOUT);
    client_prepare(&cfg);
    ack.param.suback.message_id = 1;
    mqtt_event_handler(&client, &ack);
    assert(subscribed && !session_error);
    ping_deadline = now + 500;
    assert(client_process(500) == -ETIMEDOUT);
    struct mqtt_evt pong = { .type = MQTT_EVT_PINGRESP };
    mqtt_event_handler(&client, &pong);
    assert(!ping_deadline);
    puts("PASS fragmented payload, timeout, oversize, SUBACK rejection, ID, timeout, success and PINGRESP");
    puts("PASS combined events, bounded reads, stale route, errors, timeout and HiveMQ default");
}
