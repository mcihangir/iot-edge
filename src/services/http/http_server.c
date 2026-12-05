/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file http_server.c
 * @brief Embedded HTTP server, web resources and REST API.
 * @author Mehmet Cihangir
 * @date 2026-12-04
 */

#include <stdint.h>
#include <stdio.h>
#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/net/http/server.h>
#include <zephyr/net/http/service.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_ip.h>
#include <zephyr/logging/log.h>
#include <string.h>

#include "config_manager.h"
#include "http_server.h"
#include "network_manager.h"
#include "temperature_sensor.h"
#include "system_info.h"
#include "gnss.h"
#include "tcp_client.h"

LOG_MODULE_REGISTER(http_server, CONFIG_APP_LOG_LEVEL);

#define HTTP_SERVER_PORT          80
#define HTTP_SERVER_BACKLOG       10
#define HTTP_STATUS_BUFFER_SIZE   1024
#define HTTP_CONFIG_REQUEST_BUFFER_SIZE 2048

static uint16_t http_port = HTTP_SERVER_PORT;
static uint8_t status_response[HTTP_STATUS_BUFFER_SIZE];
static uint8_t system_info_response[512];
static uint8_t gnss_response[512];
static uint8_t tcp_client_config_response[2048];

static char tcp_client_config_request[HTTP_CONFIG_REQUEST_BUFFER_SIZE];
static size_t tcp_client_config_request_len;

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
static const char *get_network_state_string(void)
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
static const char *get_tcp_client_state_string(void)
{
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
}

/**
 * @brief Handle HTTP GET requests for device status.
 *
 * @param client HTTP client context.
 * @param status HTTP request data status.
 * @param request_ctx HTTP request context.
 * @param response_ctx HTTP response context.
 * @param user_data User-defined callback data.
 *
 * @return 0 on success, negative error code on failure.
 */
static int status_handler(struct http_client_ctx *client, enum http_data_status status, const struct http_request_ctx *request_ctx, struct http_response_ctx *response_ctx, void *user_data)
{
    struct net_if *iface;
    struct in_addr *ipv4;
    struct gnss_data gnss;

    char ip_str[NET_IPV4_ADDR_LEN] = "0.0.0.0";
    char temperature_str[24] = "null";

    const char *network_status;
    const char *tcp_client_status;
    const char *temperature_status = "Unavailable";
    const char *gnss_status = "Unavailable";

    uint32_t uptime;
    int32_t temperature_mc;
    int len;

    ARG_UNUSED(client);
    ARG_UNUSED(request_ctx);
    ARG_UNUSED(user_data);

    if (status != HTTP_SERVER_DATA_FINAL) {
        return 0;
    }

    /* Retrieve current network state */
    network_status = get_network_state_string();

    /* Retrieve TCP client state */
    tcp_client_status = get_tcp_client_state_string();

    /* Retrieve IPv4 address */
    iface = net_if_get_default();

    if (iface != NULL) {
        ipv4 = net_if_ipv4_get_global_addr(iface, NET_ADDR_PREFERRED);

        if (ipv4 != NULL) {
            net_addr_ntop(AF_INET, ipv4, ip_str, sizeof(ip_str));
        }
    }

    /* Retrieve system uptime in seconds */
    uptime = (uint32_t)(k_uptime_get() / 1000);

    /* Retrieve the latest temperature measurement */
    if (temperature_sensor_get_mc(&temperature_mc) == 0) {
        uint32_t magnitude = (uint32_t)((temperature_mc < 0) ? -(int64_t)temperature_mc : temperature_mc);

        snprintf(temperature_str,
                 sizeof(temperature_str),
                 "%s%u.%03u",
                 (temperature_mc < 0) ? "-" : "",
                 (unsigned int)(magnitude / 1000),
                 (unsigned int)(magnitude % 1000));

        temperature_status = "Data available";
    }

    /* Retrieve GNSS status */
    if (gnss_get_data(&gnss) == 0) {
        if (gnss.simulated) {
            gnss_status = "Simulation";
        } else if (gnss.fix) {
            gnss_status = "Fix acquired";
        } else {
            gnss_status = "No fix";
        }
    }

    /* Generate JSON response */
    len = snprintf((char *)status_response,
                   sizeof(status_response),
                   "{"
                   "\"network\":\"%s\","
                   "\"uptime\":%u,"
                   "\"temperature\":%s,"
                   "\"ip_address\":\"%s\","
                   "\"services\":{"
                   "\"HTTP Server\":\"Running\","
                   "\"Network Manager\":\"%s\","
                   "\"Temperature Sensor\":\"%s\","
                   "\"GNSS\":\"%s\","
                   "\"TCP Client\":\"%s\","
                   "\"TCP Server\":\"Not implemented\","
                   "\"MQTT Client\":\"Not implemented\","
                   "\"HTTP Client\":\"Not implemented\","
                   "\"FTP Client\":\"Not implemented\""
                   "}"
                   "}",
                   network_status,
                   (unsigned int)uptime,
                   temperature_str,
                   ip_str,
                   network_status,
                   temperature_status,
                   gnss_status,
                   tcp_client_status);

    if (len < 0 || (size_t)len >= sizeof(status_response)) {
        LOG_ERR("Status JSON generation failed");
        return -ENOMEM;
    }

    /* Configure HTTP response */
    response_ctx->body = status_response;
    response_ctx->body_len = (size_t)len;
    response_ctx->final_chunk = true;

    LOG_DBG("Status response generated: %d bytes", len);

    return 0;
}

/**
 * @brief Handle HTTP system information requests.
 *
 * @param client HTTP client context.
 * @param status HTTP request data status.
 * @param request_ctx HTTP request context.
 * @param response_ctx HTTP response context.
 * @param user_data User-defined resource data.
 *
 * @return 0 on success, negative error code on failure.
 */
static int system_info_handler(struct http_client_ctx *client, enum http_data_status status, const struct http_request_ctx *request_ctx, struct http_response_ctx *response_ctx, void *user_data)
{
    const struct system_info *info;
    int len;

    ARG_UNUSED(client);
    ARG_UNUSED(request_ctx);
    ARG_UNUSED(user_data);

    if (status != HTTP_SERVER_DATA_FINAL) {
        return 0;
    }

    info = system_info_get();

    len = snprintf((char *)system_info_response,
                   sizeof(system_info_response),
                   "{"
                   "\"device_name\":\"%s\","
                   "\"board\":\"%s\","
                   "\"mcu\":\"%s\","
                   "\"architecture\":\"%s\","
                   "\"os\":\"%s\","
                   "\"os_version\":\"%s\","
                   "\"app_version\":\"%s\","
                   "\"flash_kb\":%u,"
                   "\"ram_kb\":%u"
                   "}",
                   info->device_name,
                   info->board,
                   info->mcu,
                   info->architecture,
                   info->os,
                   info->os_version,
                   info->app_version,
                   (unsigned int)info->flash_kb,
                   (unsigned int)info->ram_kb);

    if (len < 0 || (size_t)len >= sizeof(system_info_response)) {
        LOG_ERR("System information JSON generation failed");
        return -ENOMEM;
    }

    response_ctx->body = system_info_response;
    response_ctx->body_len = (size_t)len;
    response_ctx->final_chunk = true;

    LOG_DBG("System information response generated: %d bytes", len);

    return 0;
}

/**
 * @brief Handle HTTP GNSS positioning requests.
 *
 * @param client HTTP client context.
 * @param status HTTP request data status.
 * @param request_ctx HTTP request context.
 * @param response_ctx HTTP response context.
 * @param user_data User-defined resource data.
 *
 * @return 0 on success, negative error code on failure.
 */
static int gnss_handler(struct http_client_ctx *client, enum http_data_status status, const struct http_request_ctx *request_ctx, struct http_response_ctx *response_ctx, void *user_data)
{
    struct gnss_data data;
    uint32_t latitude;
    uint32_t longitude;
    uint32_t altitude;
    int ret;
    int len;

    ARG_UNUSED(client);
    ARG_UNUSED(request_ctx);
    ARG_UNUSED(user_data);

    if (status != HTTP_SERVER_DATA_FINAL) {
        return 0;
    }

    /* Get current GNSS data */
    ret = gnss_get_data(&data);
    if (ret < 0) {
        LOG_ERR("Failed to get GNSS data: %d", ret);
        return ret;
    }

    /* Convert signed values to absolute magnitudes */
    latitude = (uint32_t)((data.latitude_e6 < 0) ? -(int64_t)data.latitude_e6 : data.latitude_e6);
    longitude = (uint32_t)((data.longitude_e6 < 0) ? -(int64_t)data.longitude_e6 : data.longitude_e6);
    altitude = (uint32_t)((data.altitude_mm < 0) ? -(int64_t)data.altitude_mm : data.altitude_mm);

    /* Generate JSON response */
    len = snprintf((char *)gnss_response,
                   sizeof(gnss_response),
                   "{"
                   "\"latitude\":%s%u.%06u,"
                   "\"longitude\":%s%u.%06u,"
                   "\"altitude\":%s%u.%03u,"
                   "\"speed\":%u.%03u,"
                   "\"satellites\":%u,"
                   "\"fix\":%s,"
                   "\"simulated\":%s"
                   "}",
                   data.latitude_e6 < 0 ? "-" : "",
                   (unsigned int)(latitude / 1000000),
                   (unsigned int)(latitude % 1000000),
                   data.longitude_e6 < 0 ? "-" : "",
                   (unsigned int)(longitude / 1000000),
                   (unsigned int)(longitude % 1000000),
                   data.altitude_mm < 0 ? "-" : "",
                   (unsigned int)(altitude / 1000),
                   (unsigned int)(altitude % 1000),
                   (unsigned int)(data.speed_mm_s / 1000),
                   (unsigned int)(data.speed_mm_s % 1000),
                   (unsigned int)data.satellites,
                   data.fix ? "true" : "false",
                   data.simulated ? "true" : "false");

    if (len < 0 || (size_t)len >= sizeof(gnss_response)) {
        LOG_ERR("GNSS JSON generation failed");
        return -ENOMEM;
    }

    /* Configure HTTP response */
    response_ctx->body = gnss_response;
    response_ctx->body_len = (size_t)len;
    response_ctx->final_chunk = true;

    LOG_DBG("GNSS response generated: %d bytes", len);

    return 0;
}

/**
 * @brief Handle HTTP GET requests for TCP client configuration.
 *
 * @param status HTTP request data status.
  * @param response_ctx HTTP response context.
 *
 * @return 0 on success, negative error code on failure.
 */
static int tcp_client_config_get_handler(enum http_data_status status, struct http_response_ctx *response_ctx)
{
    int ret;

    if (status != HTTP_SERVER_DATA_FINAL) {
        return 0;
    }

    ret = config_get_json("tcp_client", (char *)tcp_client_config_response, sizeof(tcp_client_config_response));

    if (ret != 0) {
        LOG_ERR("TCP client configuration JSON generation failed: %d", ret);
        response_ctx->status = HTTP_500_INTERNAL_SERVER_ERROR;
        response_ctx->final_chunk = true;
        return 0;
    }

    response_ctx->body = tcp_client_config_response;
    response_ctx->body_len = strlen((char *)tcp_client_config_response);
    response_ctx->final_chunk = true;

    return 0;
}

/**
 * @brief Receive and accumulate TCP client configuration data.
 *
 * @param status HTTP request data status.
 * @param request_ctx HTTP request context.
 * @param response_ctx HTTP response context.
 *
 * @return 0 on success, negative error code on failure.
 */
static int tcp_client_config_put_handler(enum http_data_status status, const struct http_request_ctx *request_ctx, struct http_response_ctx *response_ctx)
{
    int ret;

    if (status == HTTP_SERVER_DATA_ABORTED) {
        tcp_client_config_request_len = 0;
        LOG_WRN("TCP client configuration request aborted");
        return 0;
    }

    if (request_ctx->data_len > sizeof(tcp_client_config_request) - tcp_client_config_request_len - 1) {
        tcp_client_config_request_len = 0;
        LOG_ERR("TCP client configuration request too large");
        return -ENOMEM;
    }

    if (request_ctx->data_len > 0) {
        memcpy(&tcp_client_config_request[tcp_client_config_request_len], request_ctx->data, request_ctx->data_len);
        tcp_client_config_request_len += request_ctx->data_len;
    }

    if (status != HTTP_SERVER_DATA_FINAL) {
        return 0;
    }

    tcp_client_config_request[tcp_client_config_request_len] = '\0';

    ret = config_set_json("tcp_client", tcp_client_config_request, tcp_client_config_request_len);

    tcp_client_config_request_len = 0;

    if (ret != 0) {
        LOG_ERR("TCP client configuration update failed: %d", ret);
        response_ctx->status = (ret == -EINVAL || ret == -ERANGE) ? HTTP_400_BAD_REQUEST : HTTP_500_INTERNAL_SERVER_ERROR;
        response_ctx->final_chunk = true;
        return 0;
    }

    LOG_INF("TCP client runtime configuration updated successfully");

    response_ctx->status = HTTP_204_NO_CONTENT;
    response_ctx->final_chunk = true;

    return 0;
}

/**
 * @brief Dispatch HTTP requests for TCP client configuration.
 *
 * @param client HTTP client context.
 * @param status HTTP request data status.
 * @param request_ctx HTTP request context.
 * @param response_ctx HTTP response context.
 * @param user_data User-defined callback data.
 *
 * @return 0 on success, negative error code on failure.
 */
static int tcp_client_config_handler(struct http_client_ctx *client, enum http_data_status status, const struct http_request_ctx *request_ctx, struct http_response_ctx *response_ctx, void *user_data)
{
    ARG_UNUSED(user_data);

    LOG_INF("TCP config handler: method=%d, status=%d", (int)client->method, (int)status);

    switch (client->method) {

    case HTTP_GET:
        return tcp_client_config_get_handler(status, response_ctx);

    case HTTP_PUT:
        return tcp_client_config_put_handler(status, request_ctx, response_ctx);

    default:
        return -ENOTSUP;
    }
}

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
static struct http_resource_detail_dynamic tcp_client_config_detail = {
    .common = {
        .type = HTTP_RESOURCE_TYPE_DYNAMIC,
        .bitmask_of_supported_http_methods = BIT(HTTP_GET) | BIT(HTTP_PUT),
        .content_type = "application/json",
    },
    .cb = tcp_client_config_handler,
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

//=================================== ALL RESOURCES DEFINATION ===========================================//                    
/* Static HTTP resource registration */
HTTP_RESOURCE_DEFINE(html_resource, iot_http_service, "/", &html_detail);
HTTP_RESOURCE_DEFINE(css_resource, iot_http_service, "/style.css", &css_detail);
HTTP_RESOURCE_DEFINE(js_resource, iot_http_service, "/app.js", &js_detail);

/* Dynamic HTTP resource registration */
HTTP_RESOURCE_DEFINE(status_resource, iot_http_service, "/api/v1/status", &status_detail);
HTTP_RESOURCE_DEFINE(system_info_resource, iot_http_service, "/api/v1/system/info", &system_info_detail);
HTTP_RESOURCE_DEFINE(gnss_resource, iot_http_service, "/api/v1/gnss", &gnss_detail);
HTTP_RESOURCE_DEFINE(tcp_client_config_resource, iot_http_service, "/api/v1/config/tcp-client", &tcp_client_config_detail);
//=======================================================================================================//                    

/**
 * @brief Initialize and start the application HTTP server.
 *
 * @return 0 on success, negative error code on failure.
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