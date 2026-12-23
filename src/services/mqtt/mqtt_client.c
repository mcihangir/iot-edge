/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file mqtt_client.c
 * @brief MQTT client connection and message management.
 * @author Mehmet Cihangir
 * @date 2026-12-04
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/socket.h>
#include <zephyr/net/mqtt.h>
#include <zephyr/zbus/zbus.h>

#include "mqtt_client.h"
#include "command_manager.h"
#include "update_health.h"
#include "config_manager.h"
#include "network_manager.h"
#include "app_zbus.h"

LOG_MODULE_REGISTER(mqtt_client, CONFIG_APP_LOG_LEVEL);

#include "service_session.h"

#define MQTT_THREAD_STACK_SIZE     4096
#define MQTT_THREAD_PRIORITY       7

#define MQTT_RX_BUFFER_SIZE        512
#define MQTT_TX_BUFFER_SIZE        512
#define MQTT_PAYLOAD_BUFFER_SIZE   256

#define MQTT_CONNECT_TIMEOUT_MS    10000
#define MQTT_POLL_TIMEOUT_MS       500
#define MQTT_PAYLOAD_TIMEOUT_MS    5000
#define MQTT_SUBACK_TIMEOUT_MS     10000
#define MQTT_SUBSCRIBE_ID          1
#define MQTT_FINAL_INPUT_LIMIT     4

/* MQTT client context */
static struct mqtt_client client;
static struct sockaddr_storage broker;

/* MQTT buffers */
static uint8_t rx_buffer[MQTT_RX_BUFFER_SIZE];
static uint8_t tx_buffer[MQTT_TX_BUFFER_SIZE];
static uint8_t payload_buffer[MQTT_PAYLOAD_BUFFER_SIZE];

/* Connection status */
static bool connected;
static bool transport_open;
static int session_error;
static uint32_t session_generation;
static bool reload_config;
static size_t payload_left;
static size_t payload_offset;
static int64_t payload_deadline;
static int64_t suback_deadline;
static int64_t ping_deadline;
static bool subscribed;

/* Borrow the worker's immutable configuration only for this connection. */
static const char *command_topic;
static bool command_candidate;
static uint32_t command_session;
static char response_topic[sizeof(((struct mqtt_client_config *)0)->subscribe_topic) + sizeof("/response")];

K_MSGQ_DEFINE(mqtt_replies, sizeof(struct command_reply), 2, 4);

#ifdef CONFIG_APP_DFU_MANAGER
/* Coalesce progress without displacing GPIO or reset acknowledgements. */
static struct k_spinlock snapshot_lock;
static struct command_reply latest;
static uint32_t revision, published, first_session;
static char update_host[128], update_topic[128], update_client[64], update_user[64];
static int update_port;

/** @brief Stable route tag for update correlation. Excludes the password. */
static uint32_t command_route(const struct mqtt_client_config *config)
{
    const char *fields[] = {config->host, config->username, config->client_id, config->subscribe_topic};
    uint32_t tag = 2166136261U ^ (uint32_t)config->port;
    for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
        const unsigned char *s = (const unsigned char *)fields[i];
        do {
            tag = (tag ^ *s) * 16777619U;
        } while (*s++);
    }
    return tag;
}

/** @brief Replay only to the original broker, identity and command route. */
static void bind_snapshots(const struct mqtt_client_config *config)
{
    bool changed = update_port != config->port || strcmp(update_host, config->host) ||
                   strcmp(update_topic, config->subscribe_topic) || strcmp(update_user, config->username) ||
                   strcmp(update_client, config->client_id);
    if (changed) {
        update_port = config->port;
        strcpy(update_host, config->host);
        strcpy(update_topic, config->subscribe_topic);
        strcpy(update_user, config->username);
        strcpy(update_client, config->client_id);
    }
    k_spinlock_key_t key = k_spin_lock(&snapshot_lock);
    if (changed) {
        first_session = command_session;
        latest.snapshot = false;
    }
    published = revision - (latest.snapshot ? 1U : 0U);
    k_spin_unlock(&snapshot_lock, key);
}

/** @brief Copy under the lock and publish outside it. */
static bool read_snapshot(struct command_reply *reply, uint32_t *version)
{
    k_spinlock_key_t key = k_spin_lock(&snapshot_lock);
    bool available = latest.snapshot && published != revision;
    if (available) {
        *reply = latest;
        *version = revision;
    }
    k_spin_unlock(&snapshot_lock, key);
    return available;
}
#endif

/** @brief Called by the command worker. Only the MQTT owner may access the socket. */
static int queue_reply(const struct command_reply *reply)
{
#ifdef CONFIG_APP_DFU_MANAGER
    if (reply->snapshot) {
        k_spinlock_key_t key = k_spin_lock(&snapshot_lock);
        if ((int32_t)(reply->session - first_session) >= 0) {
            latest = *reply;
            revision++;
        }
        k_spin_unlock(&snapshot_lock, key);
        return 0;
    }
#endif
    return k_msgq_put(&mqtt_replies, reply, K_NO_WAIT);
}

/** @brief Replace a final command segment or append a response segment. */
static void prepare_commands(const struct mqtt_client_config *config)
{
    const char *topic = config->subscribe_topic;
    const char *last = strrchr(topic, '/');
    size_t prefix = strlen(topic);

    command_session++;
#ifdef CONFIG_APP_DFU_MANAGER
    bind_snapshots(config);
    update_health_bind(command_session, command_route(config));
#endif
    command_candidate = false;
    command_topic = NULL;
    k_msgq_purge(&mqtt_replies);
    if (!prefix || strpbrk(topic, "+#") || !strcmp(topic, config->publish_topic)) {
        return;
    }
    if (!strcmp(last ? last + 1 : topic, "command")) {
        prefix -= strlen("command");
    }
    memcpy(response_topic, topic, prefix);
    strcpy(response_topic + prefix, !prefix || topic[prefix - 1] == '/' ? "response" : "/response");
    command_topic = topic;
    LOG_INF("MQTT command replies: %s", response_topic);
}

/** @brief Reject wildcard subscriptions, retained replay and unexpected topics. */
static bool accepts_command(const struct mqtt_publish_param *pub)
{
    const struct mqtt_utf8 *topic = &pub->message.topic.topic;

    return subscribed && command_topic &&
           !pub->retain_flag && !pub->dup_flag &&
           pub->message.topic.qos == MQTT_QOS_0_AT_MOST_ONCE && topic->utf8 &&
           topic->size == strlen(command_topic) && !memcmp(topic->utf8, command_topic, topic->size);
}

static bool session_valid(void)
{
#if defined(CONFIG_APP_CONFIG_RUNTIME)
    if (config_wait_changed(CONFIG_MQTT_CLIENT, K_NO_WAIT)) {
        reload_config = true;
    }
#endif
    return !reload_config && network_manager_get_state() == NETWORK_STATE_READY &&
           session_generation == network_manager_generation();
}

ZBUS_MSG_SUBSCRIBER_DEFINE_WITH_ENABLE(
    mqtt_subscriber,
    false
);

ZBUS_CHAN_ADD_OBS(
    outbound_data_chan,
    mqtt_subscriber,
    0
);

/**
 * @brief Discard pending outbound messages.
 */
static void client_flush(void)
{
    struct outbound_data_msg msg;
    const struct zbus_channel *chan;

    while (zbus_sub_wait_msg(&mqtt_subscriber,
                             &chan,
                             &msg,
                             K_NO_WAIT) == 0) {
    }
}

/**
 * @brief Resolve the MQTT broker address.
 *
 * @param config MQTT client configuration.
 * @return 0 on success, negative errno on failure.
 */
static int broker_resolve(const struct mqtt_client_config *config)
{
    struct zsock_addrinfo hints = {
        .ai_family = AF_INET,
        .ai_socktype = SOCK_STREAM,
    };

    struct zsock_addrinfo *result;
    char port[6];
    int ret;

    snprintf(port, sizeof(port), "%d", (int)config->port);

    ret = zsock_getaddrinfo(config->host,
                           port,
                           &hints,
                           &result);

    if (ret != 0) {
        LOG_ERR("Broker resolution failed: %d", ret);
        return -EHOSTUNREACH;
    }

    memcpy(&broker, result->ai_addr, result->ai_addrlen);

    zsock_freeaddrinfo(result);

    LOG_INF("Broker resolved: %s:%d",
            config->host, (int)config->port);

    return 0;
}

/** @brief Consume at most one available fragment. Never parse another header mid-body. */
static int payload_step(struct mqtt_client *mqtt)
{
    if (k_uptime_get() >= payload_deadline) {
        return -ETIMEDOUT;
    }
    int ret = mqtt_read_publish_payload(mqtt, payload_buffer + payload_offset, payload_left);

    if (ret == -EAGAIN || ret == -EWOULDBLOCK) {
        return 0;
    }
    if (ret <= 0 || (size_t)ret > payload_left) {
        return ret < 0 ? ret : -EIO;
    }
    payload_offset += (size_t)ret;
    payload_left -= (size_t)ret;
    if (!payload_left) {
        payload_buffer[payload_offset] = 0;
        LOG_INF("MQTT RX bytes=%u eligible=%d", (unsigned int)payload_offset, (int)command_candidate);
        if (command_candidate && session_valid()) {
            int rc = command_manager_submit(payload_buffer, payload_offset, command_session, queue_reply);

            if (rc) {
                LOG_WRN("Command submission failed: %d", rc);
            }
        }
        command_candidate = false;
    }
    return 0;
}

/** @brief Process MQTT callbacks on the owning worker. */
static void mqtt_event_handler(struct mqtt_client *mqtt, const struct mqtt_evt *evt)
{
    switch (evt->type) {

    case MQTT_EVT_CONNACK:
        if (evt->result != 0) {
            LOG_ERR("Connection rejected: %d", evt->result);
            session_error = -ECONNREFUSED;
            break;
        }

        connected = true;
        break;

    case MQTT_EVT_DISCONNECT:
        transport_open = false;
        connected = false;
        /* A rejected CONNACK may be followed immediately by DISCONNECT. */
        if (!session_error) {
            session_error = evt->result < 0 ? evt->result : -ENOTCONN;
        }
        LOG_INF("MQTT disconnected: %d", evt->result);
        break;

    case MQTT_EVT_SUBACK: {
        const struct mqtt_suback_param *ack = &evt->param.suback;

        if (evt->result || ack->message_id != MQTT_SUBSCRIBE_ID || ack->return_codes.len != 1 ||
            !ack->return_codes.data || ack->return_codes.data[0] != MQTT_QOS_0_AT_MOST_ONCE) {
            LOG_WRN("MQTT subscription rejected or malformed");
            session_error = -EACCES;
        } else {
            subscribed = true;
            suback_deadline = 0;
            LOG_INF("MQTT SUBACK received");
        }
        break;
    }

    case MQTT_EVT_PUBLISH: {
        size_t len = evt->param.publish.message.payload.len;

        if (len >= sizeof(payload_buffer)) {
            session_error = -EMSGSIZE;
            break;
        }
        command_candidate = len && !evt->result && accepts_command(&evt->param.publish);
        payload_offset = 0;
        payload_left = len;
        payload_buffer[0] = 0;
        payload_deadline = k_uptime_get() + MQTT_PAYLOAD_TIMEOUT_MS;
        if (len) {
            session_error = payload_step(mqtt);
        }
        break;
    }

    case MQTT_EVT_PINGRESP:
        ping_deadline = 0;
        break;

    default:
        break;
    }
}

/**
 * @brief Initialize the MQTT library context.
 *
 * @param config MQTT client configuration.
 */
static void client_prepare(const struct mqtt_client_config *config)
{
    /* The single MQTT worker owns both descriptors for the entire session. */
    static struct mqtt_utf8 username;
    static struct mqtt_utf8 password;

    mqtt_client_init(&client);

    prepare_commands(config);

    username.utf8 = (const uint8_t *)config->username;
    username.size = strlen(config->username);
    password.utf8 = (const uint8_t *)config->password;
    password.size = strlen(config->password);
    client.user_name = username.size ? &username : NULL;
    client.password = password.size ? &password : NULL;

    client.broker = &broker;
    client.evt_cb = mqtt_event_handler;

    client.client_id.utf8 = (const uint8_t *)config->client_id;
    client.client_id.size = strlen(config->client_id);

    client.protocol_version = MQTT_VERSION_3_1_1;
    client.transport.type = MQTT_TRANSPORT_NON_SECURE;

    client.keepalive = (uint16_t)config->keepalive_sec;
    client.clean_session = 1;

    client.rx_buf = rx_buffer;
    client.rx_buf_size = sizeof(rx_buffer);

    client.tx_buf = tx_buffer;
    client.tx_buf_size = sizeof(tx_buffer);

    connected = false;
    transport_open = false;
    session_error = 0;
    payload_left = 0;
    subscribed = false;
    suback_deadline = 0;
    ping_deadline = 0;
}

/**
 * @brief Subscribe to the configured MQTT topic.
 *
 * @param config MQTT client configuration.
 * @return 0 on success, negative errno on failure.
 */
static int client_subscribe(const struct mqtt_client_config *config)
{
    struct mqtt_topic topic = {
        .topic = {
            .utf8 = (const uint8_t *)config->subscribe_topic,
            .size = strlen(config->subscribe_topic),
        },
        .qos = MQTT_QOS_0_AT_MOST_ONCE,
    };

    struct mqtt_subscription_list subscription = {
        .list = &topic,
        .list_count = 1,
        .message_id = MQTT_SUBSCRIBE_ID,
    };

    LOG_INF("Subscribing: %s", config->subscribe_topic);

    return mqtt_subscribe(&client, &subscription);
}

/**
 * @brief Publish outbound Zbus messages to the MQTT broker.
 *
 * @param config MQTT client configuration.
 * @return 0 on success, negative errno on failure.
 */
static int client_publish(
    const struct mqtt_client_config *config)
{
    struct outbound_data_msg msg;
    const struct zbus_channel *chan;
    int ret;

    for (int i = 0; i < 8; i++) {

        ret = zbus_sub_wait_msg(&mqtt_subscriber,
                                &chan,
                                &msg,
                                K_NO_WAIT);

        if (ret == -ENOMSG) {
            return 0;
        }

        if (ret < 0) {
            return ret;
        }

        if (msg.len == 0 ||
            msg.len > sizeof(msg.payload)) {
            LOG_WRN("Invalid outbound message length");
            continue;
        }

        struct mqtt_publish_param param = {
            .message = {
                .topic = {
                    .topic = {
                        .utf8 = (const uint8_t *)
                                config->publish_topic,
                        .size = strlen(config->publish_topic),
                    },
                    .qos = MQTT_QOS_0_AT_MOST_ONCE,
                },
                .payload = {
                    .data = (uint8_t *)msg.payload,
                    .len = msg.len,
                },
            },
            .message_id = 0,
            .dup_flag = 0,
            .retain_flag = 0,
        };

        if (!session_valid()) {
            return -ECANCELED;
        }
        ret = mqtt_publish(&client, &param);

        if (ret < 0) {
            LOG_ERR("MQTT publish failed: %d", ret);
            return ret;
        }

        LOG_DBG("MQTT published: %u bytes", (unsigned int)msg.len);
    }

    return 0;
}

/** @brief Drain two replies and at most one update snapshot. Never reset on a failed publish or stale session. */
static int publish_replies(void)
{
    struct command_reply reply;

#ifdef CONFIG_APP_DFU_MANAGER
    struct update_outcome boot;
    if (command_topic && subscribed && update_health_poll(command_session, &boot)) {
        reply = (struct command_reply){ .session = command_session, .snapshot = true };
        int n = snprintf(reply.json, sizeof(reply.json),
                         "{\"id\":%u,\"cmd\":\"firmware.update\",\"status\":\"%s\",\"result\":%d}",
                         (unsigned)boot.id, boot.status, boot.result);
        if (n > 0 && (size_t)n < sizeof(reply.json)) {
            queue_reply(&reply);
        }
    }
#endif
    for (int i = 0; i < 3; i++) {
#ifdef CONFIG_APP_DFU_MANAGER
        uint32_t version = 0;
#endif
        if (i < 2) {
            if (k_msgq_get(&mqtt_replies, &reply, K_NO_WAIT)) {
                continue;
            }
        } else {
#ifdef CONFIG_APP_DFU_MANAGER
            if (!read_snapshot(&reply, &version)) {
                break;
            }
#else
            break;
#endif
        }
        if (!reply.snapshot && reply.session != command_session) {
            continue;
        }
        if (!session_valid()) {
            return -ECANCELED;
        }
        struct mqtt_publish_param param = {
            .message = {
                .topic = {
                    .topic = { .utf8 = (const uint8_t *)response_topic, .size = strlen(response_topic) },
                    .qos = MQTT_QOS_0_AT_MOST_ONCE,
                },
                .payload = { .data = (uint8_t *)reply.json, .len = strlen(reply.json) },
            },
        };
        int rc = mqtt_publish(&client, &param);

        if (rc) {
            return rc;
        }
#ifdef CONFIG_APP_DFU_MANAGER
        if (reply.snapshot) {
            published = version;
        }
#endif
        if (reply.after_send && session_valid()) {
            rc = reply.after_send();
            if (rc) {
                LOG_WRN("Post-send action failed: %d", rc);
            }
        }
    }
    return 0;
}

/**
 * @brief Wait for and process MQTT socket data.
 *
 * @param timeout_ms Maximum polling time.
 * @return 0 on success, negative errno on failure.
 */
static int client_process(int timeout_ms)
{
    struct zsock_pollfd fds = {
        .fd = client.transport.tcp.sock,
        .events = ZSOCK_POLLIN,
    };

    bool closing = false;

    /* A peer can send its final packet and FIN together. Only drain
     * immediately readable packets, with bounded work on a closing socket.
     */
    for (int i = 0; i < MQTT_FINAL_INPUT_LIMIT; ++i) {
        fds.revents = 0;
        int ret = zsock_poll(&fds, 1, closing ? 0 : timeout_ms);

        if (ret < 0) {
            return -errno;
        }
        if (fds.revents & ZSOCK_POLLNVAL) {
            return -EBADF;
        }
        if (!session_valid()) {
            return -ECANCELED;
        }
        int64_t now = k_uptime_get();
        if ((payload_left && now >= payload_deadline) || (suback_deadline && now >= suback_deadline) ||
            (ping_deadline && now >= ping_deadline)) {
            return -ETIMEDOUT;
        }
        if (fds.revents & (ZSOCK_POLLERR | ZSOCK_POLLHUP)) {
            closing = true;
        }
        if (!(fds.revents & ZSOCK_POLLIN)) {
            break;
        }

        ret = payload_left ? payload_step(&client) : mqtt_input(&client);
        if (session_error) {
            return session_error;
        }
        if (ret < 0 && ret != -EAGAIN) {
            return ret;
        }
        if (!closing || ret == -EAGAIN) {
            break;
        }
    }

    /* Never subscribe, publish or send keepalive after a terminal event. */
    return closing ? -ENOTCONN : 0;
}

/**
 * @brief Establish an MQTT broker connection.
 *
 * @return 0 on success, negative errno on failure.
 */
static int client_connect(void)
{
    int ret;
    int64_t deadline;

    LOG_INF("Connecting to MQTT broker");

    ret = mqtt_connect(&client);

    if (ret < 0) {
        return ret;
    }

    /* TCP is open even while CONNACK is pending. */
    transport_open = true;
    deadline = k_uptime_get() + MQTT_CONNECT_TIMEOUT_MS;

    /* Wait for MQTT CONNACK */
    while (!connected) {

        if (!session_valid()) {
            return -ECANCELED;
        }
        if (k_uptime_get() >= deadline) {
            return -ETIMEDOUT;
        }

        ret = client_process(MQTT_POLL_TIMEOUT_MS);

        if (ret < 0) {
            return ret;
        }
    }

    return 0;
}

/** @brief Never set options on a descriptor released by the MQTT library. */
static void client_abort(void)
{
    if (transport_open) {
        service_prepare_close(client.transport.tcp.sock, session_generation);
        transport_open = false;
    }
    mqtt_abort(&client);
    connected = false;
}

/**
 * @brief MQTT client thread entry function.
 */
static void mqtt_thread(void *p1, void *p2, void *p3)
{
    struct mqtt_client_config config;
    int ret;
    int32_t retry_ms = 0;

    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);

    LOG_INF("MQTT client started");

    while (true) {

        reload_config = false;
#if defined(CONFIG_APP_CONFIG_RUNTIME)
        config_wait_changed(CONFIG_MQTT_CLIENT, K_NO_WAIT);
#endif
        /* Read configuration */
        ret = config_get(CONFIG_MQTT_CLIENT,
                         &config,
                         sizeof(config));

        if (ret < 0) {
            LOG_ERR("Configuration read failed: %d", ret);
            k_sleep(K_SECONDS(1));
            continue;
        }

        /* Check whether MQTT client is enabled */
        if (!config.enabled) {
            LOG_INF("MQTT client disabled");

#if defined(CONFIG_APP_CONFIG_RUNTIME)
            config_wait_changed(CONFIG_MQTT_CLIENT, K_FOREVER);
#else
            k_sleep(K_FOREVER);
#endif
            continue;
        }

        /* Wait for network connectivity */
        ret = network_manager_wait_ready(K_SECONDS(5));

        if (ret < 0) {
            continue;
        }

        session_generation = network_manager_route_acquire();
        if (!session_valid()) {
            network_manager_route_release();
            retry_ms = 0;
            continue;
        }
        int watch = progress_start();
        /* Resolve broker address */
        ret = broker_resolve(&config);

        if (ret < 0) {
            goto reconnect;
        }

        if (!session_valid()) {
            goto reconnect;
        }
        /* Initialize MQTT client context */
        client_prepare(&config);

        /* Connect to MQTT broker */
        ret = client_connect();

        if (ret < 0) {
            if (ret != -ECANCELED) {
                LOG_ERR("MQTT connection failed: %d", ret);
            }
            goto disconnect;
        }

        if (!session_valid()) {
            goto disconnect;
        }
        service_keepalive(client.transport.tcp.sock);
        const struct zsock_timeval limit = { .tv_sec = 5 };
        if (zsock_setsockopt(client.transport.tcp.sock, ZSOCK_SOL_SOCKET, ZSOCK_SO_SNDTIMEO, &limit, sizeof(limit)) < 0) {
            LOG_WRN("MQTT send timeout unavailable: %d", errno);
        }
        LOG_INF("MQTT connected");
        /* Subscribe to MQTT command topic */
        ret = client_subscribe(&config);

        if (ret < 0) {
            LOG_ERR("MQTT subscribe failed: %d", ret);
            goto disconnect;
        }

        suback_deadline = k_uptime_get() + MQTT_SUBACK_TIMEOUT_MS;
        int64_t active_since = 0;
        bool enabled = false;

        /* Active MQTT session */
        while (connected && session_valid()) {

            progress_feed(watch);
            /* Process incoming MQTT packets */
            ret = client_process(MQTT_POLL_TIMEOUT_MS);

            if (ret < 0) {
                break;
            }

            if (!session_valid()) {
                break;
            }
            /* Maintain MQTT connection */
            ret = mqtt_live(&client);

            if (ret < 0 && ret != -EAGAIN) {
                break;
            }

            if (client.unacked_ping > 0 && !ping_deadline) {
                ping_deadline = k_uptime_get() + MAX(5000, (int)client.keepalive * 1000);
            }
            if (!subscribed) {
                continue;
            }
            if (!enabled) {
                ret = zbus_chan_claim(&outbound_data_chan, K_MSEC(MQTT_POLL_TIMEOUT_MS));
                if (ret < 0) {
                    break;
                }
                client_flush();
                ret = zbus_obs_set_enable(&mqtt_subscriber, true);
                zbus_chan_finish(&outbound_data_chan);
                if (ret < 0) {
                    break;
                }
                enabled = true;
                active_since = k_uptime_get();
            }
            ret = publish_replies();
            if (ret < 0) {
                break;
            }
            /* Publish outbound Zbus messages */
            ret = client_publish(&config);

            if (ret < 0) {
                break;
            }
        }

        if (enabled && k_uptime_get() - active_since >= 30000) {
            retry_ms = 0;
        }
        if (ret < 0 && ret != -ECANCELED) {
            LOG_WRN("MQTT session ended: %d", ret);
        }

disconnect:
#ifdef CONFIG_APP_DFU_MANAGER
        update_health_offline();
#endif

        /* Disable Zbus message reception */
        zbus_obs_set_enable(&mqtt_subscriber, false);

        /* Discard pending outbound messages */
        client_flush();

        if (zbus_chan_claim(&outbound_data_chan, K_MSEC(MQTT_POLL_TIMEOUT_MS)) == 0) {
            client_flush();
            zbus_chan_finish(&outbound_data_chan);
        }
        /* Close MQTT connection */
        client_abort();

reconnect:
        progress_stop(watch);
        network_manager_route_release();
        if (session_valid()) {
            service_retry(CONFIG_MQTT_CLIENT, session_generation, config.reconnect_interval_ms, &retry_ms);
        } else {
            retry_ms = 0;
        }
    }
}

/* Statically defined MQTT client thread */
K_THREAD_DEFINE(mqtt_tid,
                MQTT_THREAD_STACK_SIZE,
                mqtt_thread,
                NULL, NULL, NULL,
                MQTT_THREAD_PRIORITY,
                0,
                SYS_FOREVER_MS);

/**
 * @brief Initialize the application MQTT client service.
 */
void mqtt_service_init(void)
{
    k_thread_start(mqtt_tid);
}