
# IoT Edge

A modular Zephyr RTOS-based IoT edge platform for connectivity, telemetry, data processing, and remote device management.

## Overview

IoT Edge is an embedded firmware project designed to provide a scalable and modular architecture for IoT devices, telemetry systems, data terminals, and industrial communication applications.

The project is initially developed on the STM32 platform and aims to support multiple hardware platforms and communication interfaces.

## Hardware Platform

- Board: STM32 NUCLEO-H563ZI
- MCU: STM32H563ZI
- Architecture: ARM Cortex-M33

## Software Platform

- Zephyr RTOS
- C/C++
- West
- CMake
- Kconfig
- Device Tree

## Existing Features

Features developed in the initial firmware project and planned for migration:

- Multithreading and synchronization
- GPIO and interrupt handling
- UART communication
- Semaphore-based event handling
- Workqueues and delayed work
- Internal temperature sensor monitoring
- PWM-based LED control

## Development Roadmap

### Connectivity

- [ ] Ethernet
- [ ] DHCP and DNS
- [ ] TCP/IP and Socket API
- [ ] MQTT Publish/Subscribe
- [ ] TLS-secured communication
- [ ] LTE/5G modem integration
- [ ] PPP connectivity
- [ ] USB Host support

### Internal Communication

- [ ] Message Queue
- [ ] FIFO
- [ ] Mutex and Event
- [ ] Zbus Publish/Subscribe
- [ ] State Machine Framework (SMF)

### Hardware and System Services

- [ ] DMA
- [ ] I2C and SPI
- [ ] Custom device drivers
- [ ] Watchdog
- [x] Non-volatile storage (Settings/NVS; target validation pending)
- [ ] Power management
- [ ] MCUboot and firmware updates
- [ ] System monitoring and diagnostics

### Testing and Optimization

- [ ] Unit and integration testing
- [ ] Ztest and Twister
- [ ] Memory and stack optimization
- [ ] Performance analysis
- [ ] Error handling and automatic recovery

## Architecture

The firmware architecture is designed around the following layers:

- Application Layer
- System Services
- Internal Communication (IPC and Zbus)
- Connectivity and Networking
- Zephyr RTOS Kernel
- Device Drivers
- Hardware Abstraction Layer

## Build and Flash

Build the application from the Zephyr workspace:

```sh
west build -b nucleo_h563zi <path-to-iot-edge> -p always
```

Flash the firmware:

```sh
west flash
```

## Project Status

Under active development.

## Author

Mehmet Cihangir
