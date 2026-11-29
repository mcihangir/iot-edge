
/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file http_server.c
 * @brief Embedded HTTP server and static web resources.
 * @author Mehmet Cihangir
 * @date 2026-11-29
 */

#include <stdint.h>
#include <zephyr/kernel.h>
#include <zephyr/net/http/server.h>
#include <zephyr/net/http/service.h>
#include <zephyr/logging/log.h>

#include "http_server.h"

LOG_MODULE_REGISTER(http_server, CONFIG_LOG_DEFAULT_LEVEL);

#define HTTP_SERVER_PORT       80
#define HTTP_SERVER_BACKLOG    2

static uint16_t http_port = HTTP_SERVER_PORT;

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

/* HTTP service definition */

HTTP_SERVICE_DEFINE(iot_http_service,
                    NULL,
                    &http_port,
                    CONFIG_HTTP_SERVER_MAX_CLIENTS,
                    HTTP_SERVER_BACKLOG,
                    NULL,
                    NULL,
                    NULL);

/* HTTP resource registration */

HTTP_RESOURCE_DEFINE(html_resource, iot_http_service, "/", &html_detail);

HTTP_RESOURCE_DEFINE(css_resource, iot_http_service, "/style.css", &css_detail);

HTTP_RESOURCE_DEFINE(js_resource, iot_http_service, "/app.js", &js_detail);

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
