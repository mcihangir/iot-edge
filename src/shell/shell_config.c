/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file shell_config.c
 * @brief Shell interface for runtime configuration.
 * @author Mehmet Cihangir
 * @date 2026-12-04
 */

#include <errno.h>
#include <string.h>
#include <zephyr/sys/util.h>
#include <zephyr/shell/shell.h>
#include "config_manager.h"

/**
 * @brief Display current service configuration snapshots.
 * @param shell Shell instance.
 * @param argc Argument count.
 * @param argv Argument vector.
 * @return 0 on success, negative errno on failure.
 */
static int cmd_config_show(const struct shell *shell,
                           size_t argc,
                           char **argv)
{
    /* Reuse the stack space for each service snapshot. */
    union {
        struct network_config network;
        struct telemetry_config telemetry;
        struct tcp_client_config client;
        struct tcp_server_config server;
        struct mqtt_client_config mqtt;
        struct ftp_client_config ftp;
    } snapshot;
    int ret;

    ARG_UNUSED(argv);

    if (argc != 1) {
        return -EINVAL;
    }

    shell_print(shell, "Runtime Configuration");

    ret = config_get(CONFIG_NETWORK_POLICY, &snapshot.network, sizeof(snapshot.network));
    if (ret != 0) {
        shell_error(shell, "Network policy read failed: %d", ret);
        return ret;
    }
    shell_print(shell, "\nNetwork policy:");
    shell_print(shell, "  Ethernet: enabled=%s priority=%d", snapshot.network.ethernet.enabled ? "true" : "false", (int)snapshot.network.ethernet.priority);
    shell_print(shell, "  Wi-Fi: enabled=%s priority=%d", snapshot.network.wifi.enabled ? "true" : "false", (int)snapshot.network.wifi.priority);
    shell_print(shell, "    SSID: %s", snapshot.network.wifi.ssid);
    shell_print(shell, "    Security: %s", snapshot.network.wifi.security);
    shell_print(shell, "    Password: %s", snapshot.network.wifi.password[0] ? "set" : "empty");
    shell_print(shell, "  Cellular: enabled=%s priority=%d", snapshot.network.cellular.enabled ? "true" : "false", (int)snapshot.network.cellular.priority);

    shell_print(shell, "    APN: %s", snapshot.network.cellular.apn);
    shell_print(shell, "    Username: %s", snapshot.network.cellular.username);
    shell_print(shell, "    Password: %s", snapshot.network.cellular.password[0] ? "set" : "empty");
    shell_print(shell, "    Authentication: %s", snapshot.network.cellular.authentication);

    ret = config_get(CONFIG_TELEMETRY, &snapshot.telemetry, sizeof(snapshot.telemetry));
    if (ret != 0) {
        shell_error(shell, "Telemetry read failed: %d", ret);
        return ret;
    }
    shell_print(shell, "\nTelemetry:");
    shell_print(shell, "  Enabled: %s", snapshot.telemetry.enabled ? "true" : "false");
    shell_print(shell, "  GNSS Interval: %d ms", (int)snapshot.telemetry.gnss_interval_ms);
    shell_print(shell, "  Sensors Interval: %d ms", (int)snapshot.telemetry.sensors_interval_ms);
    shell_print(shell, "  IO Interval: %d ms", (int)snapshot.telemetry.io_interval_ms);
    shell_print(shell, "  System Interval: %d ms", (int)snapshot.telemetry.system_interval_ms);

    ret = config_get(CONFIG_TCP_CLIENT, &snapshot.client, sizeof(snapshot.client));
    if (ret != 0) {
        shell_error(shell, "TCP Client read failed: %d", ret);
        return ret;
    }
    shell_print(shell, "\nTCP Client:");
    shell_print(shell, "  Enabled: %s", snapshot.client.enabled ? "true" : "false");
    shell_print(shell, "  Host: %s", snapshot.client.host);
    shell_print(shell, "  Port: %d", (int)snapshot.client.port);
    shell_print(shell, "  Connect Timeout: %d ms", (int)snapshot.client.connect_timeout_ms);
    shell_print(shell, "  Reconnect Interval: %d ms", (int)snapshot.client.reconnect_interval_ms);

    ret = config_get(CONFIG_TCP_SERVER, &snapshot.server, sizeof(snapshot.server));
    if (ret != 0) {
        shell_error(shell, "TCP Server read failed: %d", ret);
        return ret;
    }
    shell_print(shell, "\nTCP Server:");
    shell_print(shell, "  Enabled: %s", snapshot.server.enabled ? "true" : "false");
    shell_print(shell, "  Bind Address: %s", snapshot.server.bind_address);
    shell_print(shell, "  Port: %d", (int)snapshot.server.port);
    shell_print(shell, "  Max Clients: %d", (int)snapshot.server.max_clients);

    ret = config_get(CONFIG_MQTT_CLIENT, &snapshot.mqtt, sizeof(snapshot.mqtt));
    if (ret != 0) {
        shell_error(shell, "MQTT Client read failed: %d", ret);
        return ret;
    }
    shell_print(shell, "\nMQTT Client:");
    shell_print(shell, "  Enabled: %s", snapshot.mqtt.enabled ? "true" : "false");
    shell_print(shell, "  Host: %s", snapshot.mqtt.host);
    shell_print(shell, "  Port: %d", (int)snapshot.mqtt.port);
    shell_print(shell, "  Client ID: %s", snapshot.mqtt.client_id);
    shell_print(shell, "  Username: %s", snapshot.mqtt.username);
    shell_print(shell, "  Password: %s", snapshot.mqtt.password[0] ? "set" : "empty");
    shell_print(shell, "  Publish Topic: %s", snapshot.mqtt.publish_topic);
    shell_print(shell, "  Subscribe Topic: %s", snapshot.mqtt.subscribe_topic);
    shell_print(shell, "  Keepalive: %d sec", (int)snapshot.mqtt.keepalive_sec);
    shell_print(shell, "  Reconnect Interval: %d ms", (int)snapshot.mqtt.reconnect_interval_ms);

    ret = config_get(CONFIG_FTP_CLIENT, &snapshot.ftp, sizeof(snapshot.ftp));
    if (ret != 0) {
        shell_error(shell, "FTP Client read failed: %d", ret);
        return ret;
    }
    shell_print(shell, "\nFTP Client:");
    shell_print(shell, "  Username: %s", snapshot.ftp.username);
    shell_print(shell, "  Password: %s", snapshot.ftp.password[0] ? "set" : "empty");
    return 0;
}

/**
 * @brief Read a configuration field.
 * @param shell Shell instance.
 * @param argc Argument count.
 * @param argv Argument vector.
 * @return 0 on success, negative errno on failure.
 */
static int cmd_config_get(const struct shell *shell, size_t argc, char **argv)
{
    char value[1024];
    int ret;

    if (argc == 2) {
        ret = config_get_json(argv[1], value, sizeof(value));
        if (ret < 0) {
            shell_error(shell, "Service unavailable or too large. Specify a field (%d)", ret);
            return ret;
        }
        shell_print(shell, "%s", value);
        return 0;
    }

    if (argc != 3) {
        return -EINVAL;
    }

    ret = config_get_field(argv[1], argv[2], value, sizeof(value));
    if (ret < 0) {
        shell_error(shell, "Configuration read failed: %d", ret);
        return ret;
    }

    shell_print(shell, "%s", value);
    return 0;
}

/**
 * @brief Update a configuration field.
 * @param shell Shell instance.
 * @param argc Argument count.
 * @param argv Argument vector.
 * @return 0 on success, negative errno on failure.
 */
static int cmd_config_set(const struct shell *shell, size_t argc, char **argv)
{
    int ret;

    if (argc != 4) {
        return -EINVAL;
    }

    ret = config_set_field(argv[1], argv[2], argv[3]);
    if (ret < 0) {
        shell_error(shell, "Configuration update failed: %d", ret);
        return ret;
    }

    /* Never echo user-supplied values, including credentials. */
    shell_print(shell, "%s.%s updated", argv[1], argv[2]);
    return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(config_subcommands,
    SHELL_CMD_ARG(show, NULL, "Display runtime configuration", cmd_config_show, 1, 0),
    SHELL_CMD_ARG(get, NULL, "Read runtime configuration: <service> [field] (e.g. network ethernet.priority)", cmd_config_get, 2, 1),
    SHELL_CMD_ARG(set, NULL, "Modify runtime configuration: <service> <field> <value> (e.g. network cellular.authentication pap)", cmd_config_set, 4, 0),
    SHELL_SUBCMD_SET_END
);

SHELL_CMD_REGISTER(config,
                   &config_subcommands,
                   "Application configuration management",
                   NULL);
