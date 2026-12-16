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
#include "config_manager.h"
#include "network_manager.h"
#include "app_zbus.h"

LOG_MODULE_REGISTER(mqtt_client, CONFIG_APP_LOG_LEVEL);

#define MQTT_THREAD_STACK_SIZE     4096
#define MQTT_THREAD_PRIORITY       7

#define MQTT_RX_BUFFER_SIZE        512
#define MQTT_TX_BUFFER_SIZE        512
#define MQTT_PAYLOAD_BUFFER_SIZE   256

#define MQTT_CONNECT_TIMEOUT_MS    10000
#define MQTT_POLL_TIMEOUT_MS       500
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

/**
 * @brief Handle incoming MQTT events.
 *
 * @param mqtt MQTT client context.
 * @param evt MQTT event.
 */
static void mqtt_event_handler(struct mqtt_client *mqtt,
                               const struct mqtt_evt *evt)
{
    int ret;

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

    case MQTT_EVT_SUBACK:
        LOG_INF("MQTT SUBACK received: %d", evt->result);
        break;

    case MQTT_EVT_PUBLISH: {
        size_t len = evt->param.publish.message.payload.len;

        if (len >= sizeof(payload_buffer)) {
            LOG_WRN("Incoming payload too large");
            session_error = -EMSGSIZE;
            break;
        }

        ret = mqtt_readall_publish_payload(mqtt,
                                          payload_buffer,
                                          len);

        if (ret < 0) {
            LOG_ERR("Payload read failed: %d", ret);
            session_error = ret;
            break;
        }

        payload_buffer[len] = '\0';

        LOG_INF("MQTT received: %s",
                (char *)payload_buffer);

        break;
    }

    case MQTT_EVT_PINGRESP:
        LOG_DBG("MQTT PINGRESP received");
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
        .message_id = 1,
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

        LOG_INF("MQTT published: %.*s",
                (int)msg.len, msg.payload);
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
        if (fds.revents & (ZSOCK_POLLERR | ZSOCK_POLLHUP)) {
            closing = true;
        }
        if (!(fds.revents & ZSOCK_POLLIN)) {
            break;
        }

        ret = mqtt_input(&client);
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
        network_manager_prepare_tcp_close(client.transport.tcp.sock, session_generation);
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

        session_generation = network_manager_begin_attempt(CONFIG_MQTT_CLIENT);
        if (!session_valid()) {
            network_manager_end_attempt(CONFIG_MQTT_CLIENT);
            continue;
        }
        /* Resolve broker address */
        ret = broker_resolve(&config);

        if (ret < 0) {
            goto reconnect;
        }

        if (!session_valid()) {
            network_manager_end_attempt(CONFIG_MQTT_CLIENT);
            continue;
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
        LOG_INF("MQTT connected");
        /* Subscribe to MQTT command topic */
        ret = client_subscribe(&config);

        if (ret < 0) {
            LOG_ERR("MQTT subscribe failed: %d", ret);
            goto disconnect;
        }

        /* Enable Zbus message reception */
        client_flush();
        zbus_obs_set_enable(&mqtt_subscriber, true);

        /* Active MQTT session */
        while (connected && session_valid()) {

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

            /* Publish outbound Zbus messages */
            ret = client_publish(&config);

            if (ret < 0) {
                break;
            }
        }

disconnect:

        /* Disable Zbus message reception */
        zbus_obs_set_enable(&mqtt_subscriber, false);

        /* Discard pending outbound messages */
        client_flush();

        /* Close MQTT connection */
        client_abort();

reconnect:
        network_manager_end_attempt(CONFIG_MQTT_CLIENT);
        if (session_valid()) {
            LOG_INF("MQTT reconnect in %d ms", (int)config.reconnect_interval_ms);
            network_manager_wait_change(CONFIG_MQTT_CLIENT, session_generation, K_MSEC(config.reconnect_interval_ms));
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