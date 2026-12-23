# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

# Custom Devicetree bindings
list(APPEND DTS_ROOT ${CMAKE_CURRENT_SOURCE_DIR})

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(iot_edge)

# ============================================================
# Application Include Directories
# ============================================================

target_include_directories(app PRIVATE
    include
    src/network
    ${CMAKE_CURRENT_BINARY_DIR}
)

# ============================================================
# Application Entry Point
# ============================================================

target_sources(app PRIVATE
    src/main.c
)

# ============================================================
# JSON Serialization
# ============================================================

target_sources(app PRIVATE
    src/json_schema.c
)

# ============================================================
# System
# ============================================================

target_sources(app PRIVATE
    src/system/system_info.c
)

# ============================================================
# Configuration Manager
# ============================================================

target_sources(app PRIVATE
    src/config_manager/config_manager.c
)

target_sources_ifdef(CONFIG_APP_CONFIG_PERSISTENT
    app PRIVATE
    src/config_manager/config_storage.c
)

# Embed default JSON configuration
generate_inc_file_for_target(
    app
    ${CMAKE_CURRENT_SOURCE_DIR}/config/default_config.json
    ${CMAKE_CURRENT_BINARY_DIR}/default_config.inc
)

# ============================================================
# Shell
# ============================================================

target_sources_ifdef(CONFIG_APP_CONFIG_SHELL
    app PRIVATE
    src/shell/shell_config.c
)

# ============================================================
# Inter-Process Communication (IPC)
# ============================================================

target_sources_ifdef(CONFIG_ZBUS
    app PRIVATE
    src/ipc/app_zbus.c
)

# ============================================================
# Peripherals
# ============================================================

target_sources(app PRIVATE
    src/peripherals/io.c
    src/board_demo.c
)

target_sources_ifdef(CONFIG_PWM app PRIVATE src/peripherals/pwm.c)

# ============================================================
# Sensors
# ============================================================

target_sources(app PRIVATE
    src/sensors/temperature_sensor.c
    src/sensors/gnss.c
)

# ============================================================
# Connectivity
# ============================================================

if(CONFIG_APP_MODEM_MANAGER)

    target_sources(app PRIVATE
        src/connectivity/cellular/modem_manager.c
        src/connectivity/cellular/at_client.c
    )

    target_sources_ifdef(CONFIG_SHELL
        app PRIVATE
        src/shell/shell_modem.c
    )

    # Redirect direct AT commands through the shell alias wrapper.
    if(CONFIG_SHELL AND CONFIG_SHELL_ALIASES)
        zephyr_ld_options(-Wl,--wrap=z_shell_expand_alias)
    endif()

endif()

# Future Wi-Fi and Bluetooth connectivity modules.

# ============================================================
# Network Management
# ============================================================

target_sources_ifdef(CONFIG_APP_NETWORKING
    app PRIVATE
    src/network/network_manager.c
)

# ============================================================
# Telemetry Manager
# ============================================================

target_sources(app PRIVATE
    src/telemetry/telemetry_manager.c
)

# ============================================================
# Services - TCP
# ============================================================

target_sources_ifdef(CONFIG_APP_TCP_CLIENT
    app PRIVATE
    src/services/tcp/tcp_client.c
)

# ============================================================
# Services - HTTP
# ============================================================

if(CONFIG_APP_HTTP_SERVER)

    target_sources(app PRIVATE
        src/services/http/http_server.c
    )

    # HTTP service resource linker section
    zephyr_linker_section(
        NAME http_resource_desc_iot_http_service
        KVMA RAM_REGION
        GROUP RODATA_REGION
    )

    # Web resource directories
    set(WEB_DIR ${CMAKE_CURRENT_SOURCE_DIR}/web)
    set(GEN_DIR ${ZEPHYR_BINARY_DIR}/include/generated)

    # Generate compressed web resources
    generate_inc_file_for_target(
        app
        ${WEB_DIR}/index.html
        ${GEN_DIR}/index.html.gz.inc
        --gzip
    )

    generate_inc_file_for_target(
        app
        ${WEB_DIR}/style.css
        ${GEN_DIR}/style.css.gz.inc
        --gzip
    )

    generate_inc_file_for_target(
        app
        ${WEB_DIR}/app.js
        ${GEN_DIR}/app.js.gz.inc
        --gzip
    )

    target_include_directories(app PRIVATE
        ${GEN_DIR}
    )

    zephyr_linker_sources(SECTIONS sections-rom.ld)

endif()

# ============================================================
# Services - MQTT
# ============================================================

target_sources_ifdef(CONFIG_APP_MQTT_CLIENT
    app PRIVATE
    src/services/mqtt/mqtt_client.c
)

# Firmware update control and optional serial commands
target_sources_ifdef(CONFIG_APP_DFU_MANAGER app PRIVATE src/dfu/dfu_manager.c)
target_sources_ifdef(CONFIG_APP_DFU_SHELL app PRIVATE src/shell/shell_dfu.c)

target_sources_ifdef(CONFIG_APP_MQTT_CLIENT app PRIVATE src/command/command_manager.c)

# On-demand transfers share one worker and the existing DFU guard.
if(CONFIG_APP_MQTT_CLIENT AND CONFIG_APP_DFU_MANAGER)
    target_sources(app PRIVATE
        src/services/download.c
        src/services/http/http_client.c
        src/services/ftp/ftp_client.c
        src/dfu/firmware_update.c
        src/dfu/trial.c
        src/dfu/image_hash.c
        src/dfu/staging.c
    )
endif()
