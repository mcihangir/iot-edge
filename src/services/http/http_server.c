/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file http_server.c
 * @brief Embedded HTTP server, web resources and REST API.
 * @author Mehmet Cihangir
 * @date 2026-12-06
 */

#include <stdint.h>
#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/net/http/server.h>
#include <zephyr/net/http/service.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_ip.h>
#include <zephyr/logging/log.h>

#include "config_manager.h"
#include "http_server.h"
#include "network_manager.h"
#include "temperature_sensor.h"
#include "system_info.h"
#include "gnss.h"
#include "tcp_client.h"
#include "data_types.h"
#include "json_schema.h"

LOG_MODULE_REGISTER(http_server, CONFIG_APP_LOG_LEVEL);

#define HTTP_SERVER_PORT                80
#define HTTP_SERVER_BACKLOG             10
#define HTTP_STATUS_BUFFER_SIZE         1024

static uint16_t http_port = HTTP_SERVER_PORT;

static uint8_t status_response[HTTP_STATUS_BUFFER_SIZE];
static uint8_t system_info_response[512];
static uint8_t gnss_response[512];

/* Embedded web resources */

static const uint8_t index_html_gz[] = {
    #include "index.html.gz.inc"
};

static const uint8_t style_css_gz[] = {
    #include "style.css.gz.inc"
};

static const uint8_t app_js_gz[] = {
    #include "app.js.gz.inc"
};

/* Static resource descriptors */

static struct http_resource_detail_static html_detail = {
    .common = {
        .type = HTTP_RESOURCE_TYPE_STATIC,
        .bitmask_of_supported_http_methods = BIT(HTTP_GET),
        .content_encoding = "gzip",
        .content_type = "text/html",
    },
    .static_data = index_html_gz,
    .static_data_len = sizeof(index_html_gz),
};

static struct http_resource_detail_static css_detail = {
    .common = {
        .type = HTTP_RESOURCE_TYPE_STATIC,
        .bitmask_of_supported_http_methods = BIT(HTTP_GET),
        .content_encoding = "gzip",
        .content_type = "text/css",
    },
    .static_data = style_css_gz,
    .static_data_len = sizeof(style_css_gz),
};

static struct http_resource_detail_static js_detail = {
    .common = {
        .type = HTTP_RESOURCE_TYPE_STATIC,
        .bitmask_of_supported_http_methods = BIT(HTTP_GET),
        .content_encoding = "gzip",
        .content_type = "application/javascript",
    },
    .static_data = app_js_gz,
    .static_data_len = sizeof(app_js_gz),
};

/**
 * @brief Convert the current network state to a string.
 *
 * @return String representation of the network state.
 */
static const char *network_get_state_string(void)
{
    switch (network_manager_get_state()) {
    case NETWORK_STATE_DISCONNECTED:
        return "DISCONNECTED";

    case NETWORK_STATE_CONNECTING:
        return "CONNECTING";

    case NETWORK_STATE_READY:
        return "READY";

    default:
        return "UNKNOWN";
    }
}

/**
 * @brief Convert the current TCP client state to a string.
 *
 * @return String representation of the TCP client state.
 */
static const char *tcp_client_get_state_string(void)
{
#if defined(CONFIG_APP_TCP_CLIENT)
    switch (tcp_client_get_state()) {
    case TCP_CLIENT_STATE_IDLE:
        return "Idle";

    case TCP_CLIENT_STATE_WAITING_NETWORK:
        return "Waiting for network";

    case TCP_CLIENT_STATE_CONNECTING:
        return "Connecting";

    case TCP_CLIENT_STATE_CONNECTED:
        return "Connected";

    case TCP_CLIENT_STATE_DISCONNECTED:
        return "Disconnected";

    case TCP_CLIENT_STATE_ERROR:
        return "Error";

    default:
        return "Unknown";
    }
#else
    return "Unknown";
#endif
}

/**
 * @brief Handle HTTP GET requests for device status.
 *
 * @param[in] client HTTP client context.
 * @param[in] status HTTP transaction status.
 * @param[in] request_ctx HTTP request context.
 * @param[out] response_ctx HTTP response context.
 * @param[in] user_data User-defined callback data.
 *
 * @return 0 on success, negative errno on failure.
 */
static int status_handler(
    struct http_client_ctx *client,
    enum http_transaction_status status,
    const struct http_request_ctx *request_ctx,
    struct http_response_ctx *response_ctx,
    void *user_data)
{
    struct net_if *iface;
    struct in_addr *ipv4;
    struct gnss_data gnss = {0};
    char ip_str[NET_IPV4_ADDR_LEN] = "0.0.0.0";
    int len;

    ARG_UNUSED(client);
    ARG_UNUSED(request_ctx);
    ARG_UNUSED(user_data);

    if (status != HTTP_SERVER_REQUEST_DATA_FINAL) {
        return 0;
    }

    /* Initialize device status data */
    struct device_status data = {
        .network = network_get_state_string(),
        .uptime = (uint32_t)(k_uptime_get() / 1000),
        .temperature_mc = 0,
        .temperature_valid = false,
        .ip_address = ip_str,

        .services = {
            .http_server = "Running",
            .temperature_sensor = "Unavailable",
            .gnss = "Unavailable",
            .tcp_client = tcp_client_get_state_string(),
            .tcp_server = "Unknown",
            .udp = "Unknown",
            .mqtt_client = "Unknown",
            .http_client = "Unknown",
            .ftp_client = "Unknown"
        }
    };

    data.services.network_manager = data.network;

    /* Retrieve IPv4 address */
    iface = net_if_get_default();

    if (iface != NULL) {
        ipv4 = net_if_ipv4_get_global_addr(
            iface,
            NET_ADDR_PREFERRED);

        if (ipv4 != NULL) {
            net_addr_ntop(AF_INET,
                          ipv4,
                          ip_str,
                          sizeof(ip_str));
        }
    }

    /* Retrieve temperature measurement */
    if (temperature_sensor_get_mc(&data.temperature_mc) == 0) {
        data.temperature_valid = true;
        data.services.temperature_sensor = "Data available";
    }

    /* Retrieve GNSS status */
    if (gnss_get_data(&gnss) == 0) {
        if (gnss.simulated) {
            data.services.gnss = "Simulation";
        } else if (gnss.fix) {
            data.services.gnss = "Fix acquired";
        } else {
            data.services.gnss = "No fix";
        }
    }

    /* Generate JSON response */
    len = json_encode(&schema_status,
                      &data,
                      (char *)status_response,
                      sizeof(status_response));

    if (len < 0) {
        LOG_ERR("Status JSON generation failed: %d", len);
        return len;
    }

    /* Configure HTTP response */
    response_ctx->body = status_response;
    response_ctx->body_len = (size_t)len;
    response_ctx->final_chunk = true;

    LOG_DBG("Status response generated: %d bytes", len);

    return 0;
}

/**
 * @brief Handle HTTP GET requests for system information.
 *
 * @param[in] client HTTP client context.
 * @param[in] status HTTP transaction status.
 * @param[in] request_ctx HTTP request context.
 * @param[out] response_ctx HTTP response context.
 * @param[in] user_data User-defined callback data.
 *
 * @return 0 on success, negative errno on failure.
 */
static int system_info_handler(
    struct http_client_ctx *client,
    enum http_transaction_status status,
    const struct http_request_ctx *request_ctx,
    struct http_response_ctx *response_ctx,
    void *user_data)
{
    const struct system_info *info;
    int len;

    ARG_UNUSED(client);
    ARG_UNUSED(request_ctx);
    ARG_UNUSED(user_data);

    if (status != HTTP_SERVER_REQUEST_DATA_FINAL) {
        return 0;
    }

    info = system_info_get();

    len = json_encode(&schema_system_info,
                      info,
                      (char *)system_info_response,
                      sizeof(system_info_response));

    if (len < 0) {
        LOG_ERR("System information JSON generation failed: %d", len);
        return len;
    }

    response_ctx->body = system_info_response;
    response_ctx->body_len = (size_t)len;
    response_ctx->final_chunk = true;

    LOG_DBG("System information response generated: %d bytes", len);

    return 0;
}

/**
 * @brief Handle HTTP GET requests for GNSS positioning data.
 *
 * @param[in] client HTTP client context.
 * @param[in] status HTTP transaction status.
 * @param[in] request_ctx HTTP request context.
 * @param[out] response_ctx HTTP response context.
 * @param[in] user_data User-defined callback data.
 *
 * @return 0 on success, negative errno on failure.
 */
static int gnss_handler(
    struct http_client_ctx *client,
    enum http_transaction_status status,
    const struct http_request_ctx *request_ctx,
    struct http_response_ctx *response_ctx,
    void *user_data)
{
    struct gnss_data data = {
        .type = "gnss"
    };
    int ret;
    int len;

    ARG_UNUSED(client);
    ARG_UNUSED(request_ctx);
    ARG_UNUSED(user_data);

    if (status != HTTP_SERVER_REQUEST_DATA_FINAL) {
        return 0;
    }

    ret = gnss_get_data(&data);

    if (ret < 0) {
        LOG_ERR("Failed to get GNSS data: %d", ret);
        return ret;
    }

    len = json_encode(&schema_gnss,
                      &data,
                      (char *)gnss_response,
                      sizeof(gnss_response));

    if (len < 0) {
        LOG_ERR("GNSS JSON generation failed: %d", len);
        return len;
    }

    response_ctx->body = gnss_response;
    response_ctx->body_len = (size_t)len;
    response_ctx->final_chunk = true;

    LOG_DBG("GNSS response generated: %d bytes", len);

    return 0;
}

#if defined(CONFIG_APP_CONFIG_RUNTIME)

/**
 * @brief HTTP configuration resource context.
 *
 * @note Each resource has its own buffer and request progress. The HTTP
 *       server serializes access to each dynamic resource. GET and PUT
 *       therefore reuse the same buffer within that resource.
 */
struct http_config_resource {
    const char *name;       /**< Config Manager service name. */
    char *buffer;           /**< Request and response buffer. */
    size_t capacity;        /**< Buffer capacity in bytes. */
    size_t request_len;     /**< Accumulated request body length. */
    bool overflow;          /**< Request exceeds buffer capacity. */
};

/**
 * @brief Reset configuration request progress.
 *
 * @param[in,out] resource Configuration resource context.
 */
static void http_config_reset(struct http_config_resource *resource)
{
    if (resource->request_len) {
        memset(resource->buffer, 0, resource->request_len);
    }
    resource->request_len = 0;
    resource->overflow = false;
}

/**
 * @brief Handle HTTP GET requests for a service configuration.
 *
 * @param[in,out] resource Configuration resource context.
 * @param[in] status HTTP transaction status.
 * @param[out] response_ctx HTTP response context.
 *
 * @return 0 on success, negative errno on failure.
 */
static int http_config_get_handler(
    struct http_config_resource *resource,
    enum http_transaction_status status,
    struct http_response_ctx *response_ctx)
{
    int ret;

    if (status != HTTP_SERVER_REQUEST_DATA_FINAL) {
        return 0;
    }

    ret = config_get_json(resource->name,
                          resource->buffer,
                          resource->capacity);

    if (ret < 0) {
        LOG_ERR("Configuration read failed (%s): %d", resource->name, ret);
        response_ctx->status = ret == -ENOENT ? HTTP_404_NOT_FOUND :
                               HTTP_500_INTERNAL_SERVER_ERROR;
    } else {
        response_ctx->body = (const uint8_t *)resource->buffer;
        response_ctx->body_len = strlen(resource->buffer);
    }

    response_ctx->final_chunk = true;
    return 0;
}

/**
 * @brief Receive and apply HTTP PUT configuration data.
 *
 * @param[in,out] resource Configuration resource context.
 * @param[in] status HTTP transaction status.
 * @param[in] request_ctx HTTP request context.
 * @param[out] response_ctx HTTP response context.
 *
 * @return 0 on success, negative errno on failure.
 */
static int http_config_put_handler(
    struct http_config_resource *resource,
    enum http_transaction_status status,
    const struct http_request_ctx *request_ctx,
    struct http_response_ctx *response_ctx)
{
    int ret;

    /* Discard an oversized body until its final fragment arrives. */
    if (!resource->overflow) {
        if (request_ctx->data_len >
            resource->capacity - resource->request_len - 1) {
            resource->overflow = true;
        } else if (request_ctx->data_len > 0) {
            memcpy(resource->buffer + resource->request_len,
                   request_ctx->data,
                   request_ctx->data_len);
            resource->request_len += request_ctx->data_len;
        }
    }

    if (status != HTTP_SERVER_REQUEST_DATA_FINAL) {
        return 0;
    }

    response_ctx->final_chunk = true;

    if (resource->overflow) {
        LOG_WRN("Configuration request too large (%s)", resource->name);
        response_ctx->status = HTTP_413_PAYLOAD_TOO_LARGE;
        http_config_reset(resource);
        return 0;
    }

    resource->buffer[resource->request_len] = '\0';

    ret = config_set_json(resource->name,
                          resource->buffer,
                          resource->request_len);

    http_config_reset(resource);

    if (ret < 0) {
        LOG_WRN("Configuration update failed (%s): %d", resource->name, ret);

        switch (ret) {
        case -EINVAL:
        case -ERANGE:
        case -ENOSPC:
        case -E2BIG:
            response_ctx->status = HTTP_400_BAD_REQUEST;
            break;
        case -ENOENT:
            response_ctx->status = HTTP_404_NOT_FOUND;
            break;
        default:
            response_ctx->status = HTTP_500_INTERNAL_SERVER_ERROR;
            break;
        }

        return 0;
    }

    LOG_INF("Runtime configuration accepted (%s)", resource->name);
    response_ctx->status = HTTP_204_NO_CONTENT;
    return 0;
}

/**
 * @brief Dispatch HTTP configuration requests for any registered service.
 *
 * @param[in] client HTTP client context.
 * @param[in] status HTTP transaction status.
 * @param[in] request_ctx HTTP request context.
 * @param[out] response_ctx HTTP response context.
 * @param[in,out] user_data Configuration resource context.
 *
 * @return 0 on success, negative errno on failure.
 */
static int http_config_handler(
    struct http_client_ctx *client,
    enum http_transaction_status status,
    const struct http_request_ctx *request_ctx,
    struct http_response_ctx *response_ctx,
    void *user_data)
{
    struct http_config_resource *resource = user_data;

    if (resource == NULL) {
        return -EINVAL;
    }

    /* Reset request progress on either terminal transaction notification. */
    if (status == HTTP_SERVER_TRANSACTION_ABORTED ||
        status == HTTP_SERVER_TRANSACTION_COMPLETE) {
        http_config_reset(resource);
        return 0;
    }

    switch (client->method) {
    case HTTP_GET:
        return http_config_get_handler(resource, status, response_ctx);

    case HTTP_PUT:
        return http_config_put_handler(resource, status, request_ctx,
                                       response_ctx);

    default:
        return -ENOTSUP;
    }
}

#endif /* CONFIG_APP_CONFIG_RUNTIME */

/* Dynamic resource descriptors */

static struct http_resource_detail_dynamic status_detail = {
    .common = {
        .type = HTTP_RESOURCE_TYPE_DYNAMIC,
        .bitmask_of_supported_http_methods = BIT(HTTP_GET),
        .content_type = "application/json",
    },
    .cb = status_handler,
    .user_data = NULL,
};

static struct http_resource_detail_dynamic system_info_detail = {
    .common = {
        .type = HTTP_RESOURCE_TYPE_DYNAMIC,
        .bitmask_of_supported_http_methods = BIT(HTTP_GET),
        .content_type = "application/json",
    },
    .cb = system_info_handler,
    .user_data = NULL,
};

static struct http_resource_detail_dynamic gnss_detail = {
    .common = {
        .type = HTTP_RESOURCE_TYPE_DYNAMIC,
        .bitmask_of_supported_http_methods = BIT(HTTP_GET),
        .content_type = "application/json",
    },
    .cb = gnss_handler,
    .user_data = NULL,
};

/* HTTP service definition */

HTTP_SERVICE_DEFINE(iot_http_service,
                    NULL,
                    &http_port,
                    CONFIG_HTTP_SERVER_MAX_CLIENTS,
                    HTTP_SERVER_BACKLOG,
                    NULL,
                    NULL,
                    NULL);

/* Static HTTP resource registration */

HTTP_RESOURCE_DEFINE(html_resource,
                     iot_http_service,
                     "/",
                     &html_detail);

HTTP_RESOURCE_DEFINE(css_resource,
                     iot_http_service,
                     "/style.css",
                     &css_detail);

HTTP_RESOURCE_DEFINE(js_resource,
                     iot_http_service,
                     "/app.js",
                     &js_detail);

/* Dynamic HTTP resource registration */

HTTP_RESOURCE_DEFINE(status_resource,
                     iot_http_service,
                     "/api/v1/status",
                     &status_detail);

HTTP_RESOURCE_DEFINE(system_info_resource,
                     iot_http_service,
                     "/api/v1/system/info",
                     &system_info_detail);

HTTP_RESOURCE_DEFINE(gnss_resource,
                     iot_http_service,
                     "/api/v1/gnss",
                     &gnss_detail);

#if defined(CONFIG_APP_CONFIG_RUNTIME)

/**
 * @brief Define a configuration endpoint using the shared HTTP handler.
 *
 * @param resource_id Resource identifier.
 * @param path REST endpoint path.
 * @param service_name Config Manager service name.
 * @param buffer_size Request/response buffer capacity in bytes.
 */
#define HTTP_CONFIG_RESOURCE_DEFINE(resource_id, path, service_name, buffer_size) \
    static char resource_id##_buffer[buffer_size];                              \
    static struct http_config_resource resource_id##_context = {                \
        .name = service_name,                                                   \
        .buffer = resource_id##_buffer,                                         \
        .capacity = sizeof(resource_id##_buffer),                               \
    };                                                                          \
    static struct http_resource_detail_dynamic resource_id##_detail = {         \
        .common = {                                                             \
            .type = HTTP_RESOURCE_TYPE_DYNAMIC,                                 \
            .bitmask_of_supported_http_methods = BIT(HTTP_GET) |                \
                                                 BIT(HTTP_PUT),                 \
            .content_type = "application/json",                                 \
        },                                                                      \
        .cb = http_config_handler,                                              \
        .user_data = &resource_id##_context,                                    \
    };                                                                          \
    HTTP_RESOURCE_DEFINE(resource_id##_resource, iot_http_service, path,        \
                         &resource_id##_detail)

/* Configuration endpoints: independent buffers, shared implementation. */
HTTP_CONFIG_RESOURCE_DEFINE(network_config, "/api/v1/config/network",
                            "network", 1024);
HTTP_CONFIG_RESOURCE_DEFINE(telemetry_config, "/api/v1/config/telemetry",
                            "telemetry", 512);
HTTP_CONFIG_RESOURCE_DEFINE(tcp_client_config, "/api/v1/config/tcp-client",
                            "tcp_client", 2048);
HTTP_CONFIG_RESOURCE_DEFINE(tcp_server_config, "/api/v1/config/tcp-server",
                            "tcp_server", 512);
HTTP_CONFIG_RESOURCE_DEFINE(udp_config, "/api/v1/config/udp",
                            "udp", 2048);
HTTP_CONFIG_RESOURCE_DEFINE(mqtt_client_config, "/api/v1/config/mqtt-client",
                            "mqtt_client", 4096);
HTTP_CONFIG_RESOURCE_DEFINE(http_client_config, "/api/v1/config/http-client",
                            "http_client", 2048);
HTTP_CONFIG_RESOURCE_DEFINE(ftp_client_config, "/api/v1/config/ftp-client",
                            "ftp_client", 3072);

#endif /* CONFIG_APP_CONFIG_RUNTIME */

/**
 * @brief Initialize and start the application HTTP server.
 *
 * @return 0 on success, negative errno on failure.
 */
int app_http_server_init(void)
{
    int ret;

    ret = http_server_start();

    if (ret < 0) {
        LOG_ERR("HTTP server start failed: %d", ret);
        return ret;
    }

    LOG_INF("HTTP server started on port %u", http_port);

    return 0;
}