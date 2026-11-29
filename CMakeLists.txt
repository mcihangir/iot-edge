# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

# Custom Devicetree bindings
list(APPEND DTS_ROOT ${CMAKE_CURRENT_SOURCE_DIR})

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(iot_edge)

# Application header files
target_include_directories(app PRIVATE
    include
    src/network
    src/peripherals
)

# Application entry point
target_sources(app PRIVATE
    src/main.c
)

# Peripheral modules
target_sources(app PRIVATE
    src/peripherals/uart_service.c
    src/peripherals/gpio_led.c
    src/peripherals/gpio_button.c
)

# Sensor modules
target_sources(app PRIVATE
    src/sensors/temperature_sensor.c
)

# Optional PWM LED support
target_sources_ifdef(CONFIG_APP_PWM_LED
    app PRIVATE
    src/peripherals/pwm_led.c
)

# Optional Network Manager
target_sources_ifdef(CONFIG_APP_NETWORKING
    app PRIVATE
    src/network/network_manager.c
)

# Optional TCP Client
target_sources_ifdef(CONFIG_APP_TCP_CLIENT
    app PRIVATE
    src/network/tcp/tcp_client.c
)

# Optional Application Configuration Manager
target_sources_ifdef(CONFIG_APP_CONFIG_MANAGER
    app PRIVATE
    src/config_manager/config_manager.c
    src/config_manager/config_validation.c
)

# Embed default JSON configuration into firmware
if(CONFIG_APP_CONFIG_MANAGER)

    # Convert JSON configuration into a hexadecimal byte sequence
    generate_inc_file_for_target(
        app
        ${CMAKE_CURRENT_SOURCE_DIR}/config/default_config.json
        ${CMAKE_CURRENT_BINARY_DIR}/default_config.inc
    )

    target_include_directories(app PRIVATE
        ${CMAKE_CURRENT_BINARY_DIR}
    )

endif()

# Optional Application Configuration Shell
target_sources_ifdef(CONFIG_APP_CONFIG_SHELL
    app PRIVATE
    src/config_manager/config_shell.c
)

# Optional HTTP Server
if(CONFIG_APP_HTTP_SERVER)

    target_sources(app PRIVATE
        src/network/http/http_server.c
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

    # Generate compressed HTML resource
    generate_inc_file_for_target(
        app
        ${WEB_DIR}/index.html
        ${GEN_DIR}/index.html.gz.inc
        --gzip
    )

    # Generate compressed CSS resource
    generate_inc_file_for_target(
        app
        ${WEB_DIR}/style.css
        ${GEN_DIR}/style.css.gz.inc
        --gzip
    )

    # Generate compressed JavaScript resource
    generate_inc_file_for_target(
        app
        ${WEB_DIR}/app.js
        ${GEN_DIR}/app.js.gz.inc
        --gzip
    )

    # Generated web resource headers
    target_include_directories(app PRIVATE
        ${GEN_DIR}
    )

    zephyr_linker_sources(SECTIONS sections-rom.ld)

endif()