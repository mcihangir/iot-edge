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

/* MQTT client context */
static struct mqtt_client client;
static struct sockaddr_storage broker;

/* MQTT buffers */
static uint8_t rx_buffer[MQTT_RX_BUFFER_SIZE];
static uint8_t tx_buffer[MQTT_TX_BUFFER_SIZE];
static uint8_t payload_buffer[MQTT_PAYLOAD_BUFFER_SIZE];

/* Connection status */
static bool connected;
static int session_error;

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
        LOG_INF("MQTT connected");
        break;

    case MQTT_EVT_DISCONNECT:
        connected = false;
        session_error = -ENOTCONN;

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
    mqtt_client_init(&client);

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

    int ret;

    ret = zsock_poll(&fds, 1, timeout_ms);

    if (ret < 0) {
        return -errno;
    }

    if (fds.revents & (ZSOCK_POLLERR |
                       ZSOCK_POLLHUP |
                       ZSOCK_POLLNVAL)) {
        return -ENOTCONN;
    }

    if (fds.revents & ZSOCK_POLLIN) {
        ret = mqtt_input(&client);

        if (ret < 0 && ret != -EAGAIN) {
            return ret;
        }
    }

    return session_error;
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

    deadline = k_uptime_get() + MQTT_CONNECT_TIMEOUT_MS;

    /* Wait for MQTT CONNACK */
    while (!connected) {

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

        /* Resolve broker address */
        ret = broker_resolve(&config);

        if (ret < 0) {
            goto reconnect;
        }

        /* Initialize MQTT client context */
        client_prepare(&config);

        /* Connect to MQTT broker */
        ret = client_connect();

        if (ret < 0) {
            LOG_ERR("MQTT connection failed: %d", ret);
            goto disconnect;
        }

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
        while (connected) {

            /* Process incoming MQTT packets */
            ret = client_process(MQTT_POLL_TIMEOUT_MS);

            if (ret < 0) {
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
        mqtt_abort(&client);
        connected = false;

reconnect:

        LOG_INF("MQTT reconnect in %d ms",
                (int)config.reconnect_interval_ms);

#if defined(CONFIG_APP_CONFIG_RUNTIME)
        config_wait_changed(
            CONFIG_MQTT_CLIENT,
            K_MSEC(config.reconnect_interval_ms));
#else
        k_sleep(K_MSEC(config.reconnect_interval_ms));
#endif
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