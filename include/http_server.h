/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file http_server.h
 * @brief Embedded HTTP server public interface.
 * @author Mehmet Cihangir
 * @date 2026-11-29
 */

#ifndef APP_HTTP_SERVER_H_
#define APP_HTTP_SERVER_H_

/**
 * @brief Initialize and start the application HTTP server.
 *
 * @return 0 on success, negative error code on failure.
 */
int app_http_server_init(void);

#endif /* APP_HTTP_SERVER_H_ */