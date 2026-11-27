# Ethernet Integration Guide — STM32 NUCLEO-H563ZI

**Project:** IoT Edge | **Platform:** Zephyr v4.3.0 | **Board:** `nucleo_h563zi`

This guide is a technical reference, not a terminal transcript. Source-level findings are distinguished from proposed application integration.

## 1. Overview

The IoT Edge application uses Zephyr RTOS v4.3.0 on the STM32 NUCLEO-H563ZI board. This document describes the Ethernet hardware interface and the existing board-level Devicetree configuration and explains how to configure and integrate application-level networking.

## 2. Hardware architecture

The STM32H563 integrates an Ethernet MAC (Media Access Control). An external LAN8742A PHY (Physical Layer Transceiver) connects the MAC to the physical Ethernet network through RMII (Reduced Media Independent Interface).

RMII supports 10/100 Mbps Ethernet using two-bit transmit and receive data paths and a 50 MHz reference clock. MDIO and MDC provide a separate PHY management interface.

![Ethernet MAC-to-PHY interface](assets/ethernet-rmii.png)

| Signal | STM32 pin | Direction (relative to MAC) | Purpose |
| --- | --- | --- | --- |
| TXD0 | PG13 | Output | Transmit data bit 0 |
| TXD1 | PB15 | Output | Transmit data bit 1 |
| TX_EN | PG11 | Output | Transmit enable |
| RXD0 | PC4 | Input | Receive data bit 0 |
| RXD1 | PC5 | Input | Receive data bit 1 |
| CRS_DV | PA7 | Input | Carrier sense / receive data valid |
| REF_CLK | PA1 | Input | 50 MHz reference clock |
| MDIO | PA2 | Bidirectional | PHY management data |
| MDC | PC1 | Output | PHY management clock |

The MAC handles Ethernet frame transmission and reception. The PHY handles physical-layer signaling on the Ethernet link. RMII is a hardware interface, not an application-level network protocol.

### 2.1 MAC, PHY and the physical network

The evaluation board (EVB) already provides the Ethernet MAC-to-PHY wiring. No external jumper wiring is required for the standard onboard Ethernet interface. Connect the RJ45 connector to a switch or router on a DHCP-enabled LAN for the initial exercise.

The MAC is a digital peripheral inside the MCU. It processes Ethernet frame headers, MAC addresses and frame transmission/reception. The external PHY converts digital symbols into electrical signaling on the cable. The RJ45 connector and magnetics provide the physical connection. A MAC address identifies a link-layer interface; an IPv4 address identifies a network-layer endpoint. Neither is the MDIO PHY address.

### 2.2 RMII timing and direction

RMII reduces the pin count compared with MII by using two data bits per direction. At 100 Mbps, two bits per 50 MHz clock cycle provide a nominal 100 Mbit/s data rate. At 10 Mbps the interface uses the same reference clock with repeated data. Actual application throughput is lower because of protocol overhead and processing limitations.

TX_EN indicates valid transmit data; CRS_DV combines carrier sense and receive data valid. TX and RX paths are separate. The reference clock is shared by the MAC and PHY; the board pin assignment identifies PA1 as the MAC reference-clock input. The exact oscillator/clock source is a board schematic detail and is not established by the Devicetree alone.

### 2.3 Ethernet data path versus management path

![Ethernet data and management paths](assets/ethernet-paths.png)

MDIO/MDC is analogous to a register-access control bus, not a second Ethernet data interface. A successful PHY register access does not establish that frame transmission, IP addressing or TCP connectivity works. Conversely, a negotiated physical link does not imply that DHCP has succeeded.

The MAC typically transfers frames using DMA descriptors and buffers in RAM. The HAL configures the peripheral and DMA, while the Zephyr driver adapts frame reception and transmission to the networking stack. DMA buffer placement, alignment and cache coherency are driver/platform responsibilities; application code should not directly manipulate these buffers for ordinary sockets.

## 3. Devicetree configuration

Zephyr describes hardware through a hierarchy of SoC, board and application Devicetree files.

![Devicetree hierarchy](assets/devicetree-hierarchy.png)

- **SoC DTSI:** Defines the integrated peripheral resources, including register addresses, interrupts, clocks and compatible properties.
- **Board common DTSI:** Describes hardware shared by board variants.
- **Board DTS:** Enables the Ethernet MAC and MDIO controller, selects RMII pins and associates the PHY with the MAC.
- **Application overlay:** Overrides or extends hardware definitions when required by the application.
- **Generated Devicetree:** `build/primary/zephyr/zephyr.dts` contains the final merged hardware description for the current VS Code build layout.

### SoC-level configuration

The STM32H563 definition resides in `dts/arm/st/h5/stm32h563.dtsi`. The relevant nodes are:

```dts
mac: ethernet {
    compatible = "st,stm32h7-ethernet", "st,stm32-ethernet";
    interrupts = <106 0>;
    clock-names = "mac-clk-tx", "mac-clk-rx";
    clocks = <&rcc STM32_CLOCK(AHB1, 20)>,
             <&rcc STM32_CLOCK(AHB1, 21)>;
    status = "disabled";
};

mdio: mdio {
    compatible = "st,stm32-mdio";
    #address-cells = <1>;
    #size-cells = <0>;
    status = "disabled";
};
```

| Property | Meaning |
| --- | --- |
| `mac:` | Node label used by references such as `&mac`. |
| `ethernet` | Node name; it need not contain an `@address` suffix. |
| `compatible` | Ordered hardware compatibility identifiers, from more specific to more general. The H7 identifier does not change the H5 MCU family. |
| `interrupts` | Interrupt number 106 and priority 0, interpreted using the interrupt controller binding. |
| `clocks` | References to RCC clock controls for the MAC. |
| `clock-names` | Names used to identify clock entries. |
| `status` | Hardware availability in the merged tree. |
| `#address-cells`, `#size-cells` | MDIO child addressing format: one address cell and no size cell. |

A SoC definition describes reusable silicon resources, whereas a board describes which resources are wired and usable. A different board with the same MCU may leave Ethernet disabled. The board DTS includes common board and SoC definitions; the application overlay is applied afterwards. The final merged tree is the effective hardware description, not any individual source file.

### Board-level configuration

The following excerpt summarizes the relevant board configuration for reference (unrelated properties omitted):

```dts
&mac {
    status = "okay";
    pinctrl-0 = <&eth_rxd0_pc4 &eth_rxd1_pc5
                 &eth_ref_clk_pa1 &eth_crs_dv_pa7
                 &eth_tx_en_pg11 &eth_txd0_pg13
                 &eth_txd1_pb15>;
    pinctrl-names = "default";
    phy-connection-type = "rmii";
    phy-handle = <&eth_phy>;
};

&mdio {
    status = "okay";
    pinctrl-0 = <&eth_mdio_pa2 &eth_mdc_pc1>;
    pinctrl-names = "default";

    eth_phy: ethernet-phy@0 {
        compatible = "ethernet-phy";
        reg = <0x00>;
    };
};
```

### Understanding pinctrl and references

`&mac` and `&mdio` reopen existing nodes rather than creating new peripherals. `pinctrl-0` contains references to pin configuration groups; `pinctrl-names = "default"` identifies the normal operating state. The pinctrl driver applies the alternate-function configuration so that the MCU pins carry Ethernet signals rather than ordinary GPIO signals. `phy-handle` is a phandle reference to the labeled PHY node. The PHY is a child of MDIO because its management address belongs to that bus, even though frame data travels through RMII.

An overlay changes only the properties it explicitly supplies. Repeating `status = "okay"` in the application is a deliberate project visibility policy, not a hardware requirement. Inherited pin assignments, clocks and PHY references remain intact.

### MAC-to-PHY association

`phy-handle = <&eth_phy>;` links the MAC node to the PHY node, allowing the Ethernet driver to identify its associated PHY. The `phy-connection-type` property selects RMII.

### MDIO and PHY management

MDIO (Management Data Input/Output) is a management interface, not the Ethernet frame data path. MDC supplies its clock. Through PHY registers, the driver can perform or monitor:

- Ethernet link status (including whether a link has been established over the cable).
- Auto-negotiation.
- Negotiated speed (10/100 Mbps).
- Full-duplex or half-duplex operation.
- PHY reset.

`reg = <0x00>;` specifies the PHY address on the MDIO bus, not an MCU memory-mapped register address or an IP address. Similar to an I2C device address, it identifies a device on the bus. Clause 22 MDIO supports PHY addresses 0–31.

### Application overlay

File: `boards/nucleo_h563zi.overlay`. Append these nodes to the existing overlay; retain the PWM and GPIO definitions.

```dts
/* Ethernet hardware */
&mac {
    status = "okay";
};

&mdio {
    status = "okay";
};

&eth_phy {
    status = "okay";
};
```

The board already supplies these definitions. Repeating the status explicitly documents application intent; pinctrl and PHY association remain inherited. To disable the hardware, set all three statuses to `disabled`. Do not remove the inherited board definitions.

## 4. Software architecture and driver selection

![Networking software stack](assets/network-stack.png)

The SoC definition in `dts/arm/st/h5/stm32h563.dtsi` declares the MAC with `compatible = "st,stm32h7-ethernet", "st,stm32-ethernet"`, interrupt 106 and AHB1 TX/RX clocks. The H7-compatible string describes peripheral compatibility, not the MCU family. The SoC defaults to disabled; the board enables it.

![Build-time driver selection](assets/driver-selection.png)

In `drivers/ethernet/Kconfig.stm32_hal`, `ETH_STM32_HAL` defaults to y when its dependencies are met, including `DT_HAS_ST_STM32_ETHERNET_ENABLED`. It selects STM32 HAL Ethernet, HWINFO and PINCTRL. The HAL API choice permits V2 for STM32H5; V1 is restricted to F1/F2.

| Source | Role / expected selection |
| --- | --- |
| `eth_stm32_hal_common.c` | Common driver implementation |
| `eth_stm32_hal_v2.c` | STM32H5 HAL implementation |
| `eth_stm32_hal_v1.c` | Legacy implementation, not selected |
| `eth_stm32_hal_ptp.c` | Optional PTP support |

The Ethernet CMake rules select these sources using `CONFIG_ETH_STM32_HAL`, `CONFIG_ETH_STM32_HAL_API_V2` and related symbols. The expected selection follows the local source rules; a successful application build has not yet been established.

### 4.1 From Devicetree to generated Kconfig symbols

Zephyr processes Devicetree bindings and enabled nodes during configuration. For an enabled node compatible with `st,stm32-ethernet`, the generated Kconfig condition is `DT_HAS_ST_STM32_ETHERNET_ENABLED`. Hyphens and commas in the compatible identifier become underscores in the uppercase symbol. This is a generated condition, not a user feature that should be manually assigned in `prj.conf`.

The relevant driver rule from `drivers/ethernet/Kconfig.stm32_hal` is shown below (unrelated selections omitted):

```kconfig
menuconfig ETH_STM32_HAL
    bool "STM32 HAL Ethernet driver"
    default y
    depends on DT_HAS_ST_STM32_ETHERNET_ENABLED
    select USE_STM32_HAL_ETH
    select HWINFO
    select PINCTRL
    imply CRC
```

The enabled node satisfies the hardware condition. When the enclosing Ethernet software dependencies are also satisfied, `default y` enables the driver. Its `select` statements activate supporting HAL, hardware information and pinctrl functionality. The `imply CRC` statement is weaker than `select` and respects dependency/user constraints.

| Kconfig construct | Purpose |
| --- | --- |
| `bool` | Boolean feature; a prompt makes it user-visible when dependencies permit. |
| `default y` | Default value, subject to dependencies and explicit configuration. |
| `depends on` | Limits the availability and value of a symbol. It does not enable the prerequisite. |
| `select` | Reverse dependency that forces another symbol; use carefully because it can bypass its direct dependencies. |
| `imply` | Weak reverse dependency. |
| `menuconfig` | Boolean or other symbol intended to organize related options in a menu. |
| `choice` | Mutually exclusive alternatives for a Boolean choice. |

Kconfig source declarations use names without `CONFIG_`; application configuration, generated C macros and CMake conditions use the `CONFIG_` prefix.

### 4.2 HAL API generation selection

The driver Kconfig contains the following choice (help text and unrelated selections omitted):

```kconfig
choice ETH_STM32_HAL_API_VERSION
    prompt "STM32Cube HAL Ethernet version"

config ETH_STM32_HAL_API_V2
    bool "Use official STM32Cube HAL driver"
    depends on SOC_SERIES_STM32F4X || SOC_SERIES_STM32F7X || SOC_SERIES_STM32H5X || SOC_SERIES_STM32H7X || SOC_SERIES_STM32H7RSX || SOC_SERIES_STM32N6X

config ETH_STM32_HAL_API_V1
    bool "Use legacy STM32Cube HAL driver"
    depends on SOC_SERIES_STM32F1X || SOC_SERIES_STM32F2X

endchoice
```

The STM32H563 belongs to STM32H5X. Therefore V2 is the eligible choice for the HAL driver, and V1 is not. This is a software API generation distinction, not an Ethernet speed or protocol version. The H7 compatible identifier alone does not prove that the separate `eth_dwmac_stm32h7x.c` driver is selected.

### 4.3 CMake source inclusion

The relevant rules in `drivers/ethernet/CMakeLists.txt` are:

```cmake
if(CONFIG_ETH_STM32_HAL)
  zephyr_library_sources(eth_stm32_hal_common.c)
  zephyr_library_sources_ifdef(CONFIG_ETH_STM32_HAL_API_V1 eth_stm32_hal_v1.c)
  zephyr_library_sources_ifdef(CONFIG_ETH_STM32_HAL_API_V2 eth_stm32_hal_v2.c)
  zephyr_library_sources_ifdef(CONFIG_PTP_CLOCK_STM32_HAL eth_stm32_hal_ptp.c)
endif()
```

Kconfig resolves feature values; CMake uses those values to construct the build source list. The compiler does not independently choose a driver based on the board name. The expected STM32H5 HAL build contains the common implementation and V2 implementation. PTP (Precision Time Protocol) is optional and not required for DHCP/TCP/MQTT. These are source-level expectations, not a confirmed build result.

### 4.4 Runtime networking layers

![Protocol encapsulation](assets/protocol-encapsulation.png)

| Layer | Responsibility |
| --- | --- |
| Application | Temperature telemetry, PWM commands and business logic. |
| MQTT | Publish/subscribe messaging over a TCP connection. |
| BSD sockets | Application API for transport endpoints (`socket`, `connect`, `send`, `recv`). |
| TCP / UDP | Reliable ordered byte stream / connectionless datagrams. |
| IPv4 | Logical addressing and packet routing. |
| Ethernet L2 | Local frame delivery and link-layer addressing; ARP resolves IPv4 neighbors to MAC addresses. |
| Zephyr driver / HAL | Adapt network packets to the hardware and manage MAC/DMA operation. |
| MAC / PHY | Frame processing and physical transmission. |

BSD sockets are an API, not an additional on-wire protocol. TCP does not preserve application message boundaries. MQTT defines its own message framing on the TCP byte stream. DHCP uses UDP rather than TCP because the client initially has no assigned IPv4 address. ICMP echo (ping) tests IP connectivity without requiring a TCP server.

### 4.5 Driver execution model and configuration options

The Ethernet driver bridges Zephyr network packets and STM32Cube HAL. On transmission, the networking stack hands a packet to the Ethernet driver, which prepares the hardware transfer. On reception, the MAC/DMA receives frames into memory; the driver handles receive processing and delivers packets to the stack. Interrupt handling, worker scheduling and buffer ownership are distinct from the application thread that calls a socket API. The exact descriptor handling is implementation-specific and is not established by Kconfig alone.

The local `Kconfig.stm32_hal` defines the following options. Their defaults are source-level defaults, not measurements or final generated configuration values.

| Option (without CONFIG_ prefix) | Default / condition | Meaning for H563 |
| --- | --- | --- |
| `ETH_STM32_HAL_RX_THREAD_STACK_SIZE` | 1500 | Stack allocation for driver receive thread, in bytes. Not an Ethernet frame-size setting. |
| `ETH_STM32_HAL_RX_THREAD_PRIO` | 2 | Receive thread scheduling priority; not NVIC interrupt priority. |
| `ETH_STM32_HAL_RX_THREAD_PREEMPTIVE` | y if `NET_TC_THREAD_PREEMPTIVE`; requires `PREEMPT_ENABLED` | Experimental preemptive RX scheduling. Do not enable merely because Ethernet is used. |
| `ETH_STM32_HAL_USE_DTCM_FOR_DMA_BUFFER` | y, STM32F7X only | Not applicable to H563 under this rule. |
| `ETH_STM32_HW_CHECKSUM` | depends on `!SOC_SERIES_STM32H5X` | Unavailable on H563 through this driver option; do not force it. |
| `ETH_STM32_HAL_TX_ASYNC` | requires HAL API V2 | Optional asynchronous transmission; not required for DHCP. |
| `PTP_CLOCK_STM32_HAL` | default y when PTP dependencies are met | H5 eligible, but PTP is not needed for initial networking. |
| `ETH_STM32_MULTICAST_FILTER` | optional | Hardware multicast hash filtering; not needed for initial unicast tests. |

Zephyr uses negative priorities for cooperative threads and nonnegative priorities for preemptible threads. Driver-specific scheduling configuration determines the effective priority; the Kconfig value alone does not establish the complete runtime scheduling behavior. A receive thread stack is separate from DMA buffers, network packet pools and application thread stacks. Increasing any of these consumes RAM and should be motivated by observed resource needs.

The HAL driver additionally selects `ETH_DSA_SUPPORT_DEPRECATED`. It selects `USE_STM32_HAL_RIF` only on N6 and `NOCACHE_MEMORY` on the specified H7 Cortex-M7 or N6 configurations. These conditional selections should not be copied into the H563 application configuration. `HWINFO` provides hardware identification facilities, `PINCTRL` configures peripheral pins, and `USE_STM32_HAL_ETH` includes the HAL Ethernet implementation. `imply CRC` is a weak dependency, not proof of hardware checksum offload.

### 4.6 Build-time configuration versus runtime initialization

Devicetree describes devices, Kconfig resolves software availability, CMake selects translation units, and the compiler/linker produce firmware. At runtime Zephyr initializes registered devices and network interfaces. These are different phases: an enabled node is not a running interface; a compiled driver is not a negotiated link; a negotiated link is not an IP address. Application readiness must be based on runtime events rather than a compile-time macro.

`DT_HAS_ST_STM32_ETHERNET_ENABLED` describes the existence of a matching enabled node. It is not a device handle. A driver can use Devicetree-generated macros to obtain resources and instantiate devices. `DT_NODELABEL(mac)` identifies a node at compile time; `DEVICE_DT_GET()` obtains a device reference where a corresponding device exists; `device_is_ready()` checks initialization readiness. For ordinary networking, use `net_if` and socket APIs rather than directly operating the MAC device. A device and a network interface are different abstractions.

## 5. Application configuration

Devicetree controls hardware availability; Kconfig controls software features. Keep these separate. For the initial integration use explicit native Zephyr settings rather than forcing the entire dependency tree with `select`.

### prj.conf

Append to the existing configuration:

```ini
# Ethernet networking
CONFIG_NETWORKING=y
CONFIG_NET_L2_ETHERNET=y
CONFIG_NET_IPV4=y
CONFIG_NET_IPV6=n
CONFIG_NET_TCP=y
CONFIG_NET_UDP=y
CONFIG_NET_DHCPV4=y
CONFIG_NET_MGMT=y
CONFIG_NET_MGMT_EVENT=y
CONFIG_NET_SOCKETS=y

# Optional diagnostics
CONFIG_SHELL=y
CONFIG_NET_SHELL=y
```

UDP is needed for DHCP. IPv6 is intentionally disabled for the initial IPv4 exercise. Socket support is included for the subsequent TCP milestone. The shell is optional.

### Native configuration rationale

| Symbol | Purpose |
| --- | --- |
| `NETWORKING` | Enables the Zephyr networking subsystem. |
| `NET_L2_ETHERNET` | Enables Ethernet link-layer support. |
| `NET_IPV4` / `NET_IPV6` | Select network-layer protocol families. |
| `NET_TCP` / `NET_UDP` | Enable transport implementations. UDP is required for DHCPv4. |
| `NET_DHCPV4` | Includes the DHCPv4 client implementation; does not itself guarantee startup. |
| `NET_MGMT` / `NET_MGMT_EVENT` | Management APIs and asynchronous network event delivery. |
| `NET_SOCKETS` | BSD socket API for subsequent application connections. |
| `SHELL` / `NET_SHELL` | Optional interactive diagnostics over the configured shell backend. |

The application uses native Zephyr symbols to express stack requirements, and an application-specific symbol to control its own network manager. This deliberately separates platform capability from application behavior. The existing GPIO, sensor, PWM and debug options remain unchanged.

### Configuration ownership and the application switch

The application overlay intentionally repeats `status = "okay"` even though the board DTS already enables Ethernet. This is a project policy for visibility, not a technical requirement of the standard board. Keep inherited pin assignments rather than duplicating them unless the hardware changes. Removing the application override would restore the board default, which is enabled, not disabled.

A first design considered `select NETWORKING` and `select NET_L2_ETHERNET` from `APP_NETWORKING`. This guide instead uses explicit native settings and a dependency-based application feature. `select` can force a symbol despite unmet dependencies; `depends on` does not turn prerequisites on. Consequently, the application switch alone cannot remove all networking. Paired profiles below solve that separate requirement. Do not mix both approaches in the same configuration.

### Kconfig — application feature

Append to the existing application Kconfig (retain `source "Kconfig.zephyr"` and existing PWM configuration):

```kconfig
config APP_NETWORKING
    bool "Enable application Ethernet networking"
    depends on NETWORKING && NET_L2_ETHERNET
    depends on NET_IPV4 && NET_DHCPV4 && NET_MGMT_EVENT
    depends on DT_HAS_ST_STM32_ETHERNET_ENABLED
    default n
    help
      Enable the IoT Edge Ethernet network manager.
```

Add `CONFIG_APP_NETWORKING=y` to `prj.conf` once the network manager source exists. This dependency-based approach avoids forcing potentially unmet Zephyr dependencies through `select`.

### CMakeLists.txt — conditional source inclusion

After creating the source file, append:

```cmake
target_sources_ifdef(CONFIG_APP_NETWORKING app
    src/network/network_manager.c)
```

Guard calls from `main.c` with `#if defined(CONFIG_APP_NETWORKING)`. Do not add a nonexistent source to CMake.

## 6. DHCP and network manager (next implementation)

Suggested files:

```text
src/network/network_manager.c
include/network_manager.h
```

The manager should obtain the intended Ethernet interface, register a DHCP-bound event callback, start DHCP and publish network readiness to other application components. For the initial single-interface board, `net_if_get_default()` is sufficient; select the Ethernet interface explicitly when adding cellular or other interfaces.

```c
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/net_event.h>
#include <zephyr/net/dhcpv4.h>
#include <zephyr/sys/printk.h>
#include <errno.h>

static struct net_mgmt_event_callback dhcp_cb;

static void dhcp_handler(struct net_mgmt_event_callback *cb,
                         uint64_t event, struct net_if *iface)
{
    ARG_UNUSED(cb);
    ARG_UNUSED(iface);
    if (event == NET_EVENT_IPV4_DHCP_BOUND) {
        printk("DHCP lease acquired\n");
    }
}

int network_manager_init(void)
{
    struct net_if *iface = net_if_get_default();
    if (!iface) {
        return -ENODEV;
    }
    net_mgmt_init_event_callback(&dhcp_cb, dhcp_handler,
                                 NET_EVENT_IPV4_DHCP_BOUND);
    net_mgmt_add_event_callback(&dhcp_cb);
    net_dhcpv4_start(iface);
    return 0;
}
```

This is a proposed initial implementation, not tested code. Call once from application initialization; do not start DHCP twice if another initialization mechanism already starts it. Declare `int network_manager_init(void);` in the header. A production manager should handle link loss, address changes and readiness synchronization before starting TCP/MQTT.

### DHCP lifecycle and readiness

![DHCP lifecycle](assets/dhcp-lifecycle.png)

DHCP normally follows Discover, Offer, Request and Acknowledge (DORA). The client uses UDP port 68 and the server uses UDP port 67. A successful lease may supply an IPv4 address, subnet mask, default gateway and DNS information. A cable link is only the first prerequisite; a DHCP-bound event indicates address acquisition, not necessarily Internet or broker reachability.

| API | Responsibility |
| --- | --- |
| `net_if_get_default()` | Obtain the default Zephyr network interface. |
| `net_mgmt_init_event_callback()` | Initialize persistent callback storage and event mask. |
| `net_mgmt_add_event_callback()` | Register the callback before starting DHCP. |
| `net_dhcpv4_start()` | Start DHCP asynchronously on the selected interface. |
| `NET_EVENT_IPV4_DHCP_BOUND` | Notify the application that a DHCP lease has been bound. |

The callback object must remain valid after initialization returns. Register before starting DHCP to avoid missing the initial event. Keep callbacks short; hand off longer work to a thread or workqueue. A future network manager should track link loss, address removal and reconnect behavior. A semaphore can notify a waiting worker; persistent readiness state is also needed because a semaphore alone does not represent subsequent disconnection.

The example is intentionally minimal. It does not yet filter events by interface, expose a readiness API, handle lease loss or implement a reconnect policy. These are future implementation requirements, not completed features.

## 7. Enable and disable policy

| Layer | Enabled | Disabled |
| --- | --- | --- |
| Overlay | MAC, MDIO, PHY okay | All three disabled |
| Zephyr software | Networking and protocol settings y | Remove networking-dependent settings; set NETWORKING=n |
| Application | APP_NETWORKING=y | APP_NETWORKING=n |
| CMake | Manager included | Manager omitted |

Kconfig cannot directly change Devicetree status. Disabling APP_NETWORKING alone removes the application manager, not necessarily the network stack or hardware drivers. For complete feature removal, change both overlay and software settings; future paired build profiles can automate this. Other enabled peripherals may still require shared drivers or HAL components.

### Optional paired build profiles

![Feature configuration layers](assets/feature-configuration.png)

For a single build-time selection, maintain paired software and hardware profiles rather than expecting Kconfig to rewrite Devicetree. For example, `conf/network-off.conf` can set `CONFIG_APP_NETWORKING=n` and `CONFIG_NETWORKING=n`, and `boards/network-off.overlay` can set MAC, MDIO and PHY statuses to `disabled`. Keep networking-dependent explicit `y` assignments out of the off profile and common configuration to avoid unmet-dependency warnings. Select both files together in the build configuration; ensure the off overlay is applied after the board overlay. The enabled profile supplies the native network settings and the application feature. This is a proposed organization, not a tested profile implementation.

| Configuration | Hardware nodes | Network stack | Manager |
| --- | --- | --- | --- |
| Full Ethernet | Enabled | Enabled | Enabled |
| Stack-only diagnostics | Enabled | Enabled | Disabled |
| Complete Ethernet-off profile | Disabled | Disabled | Disabled |

Disabling the manager alone is useful for diagnostics but does not remove the stack. Disabling hardware alone while requesting the manager creates an inconsistent configuration. Shared HAL or pinctrl code may remain because other peripherals need it. Devicetree status is not a guarantee of physical power removal.

### 7.1 Concrete paired profile layout (proposed)

For reproducible builds with one profile choice, retain the common application settings in `prj.conf` and move all explicit networking options out of it into `conf/network-on.conf`. Include `CONFIG_APP_NETWORKING=y` there only after creating the manager. Put `CONFIG_NETWORKING=n` and `CONFIG_APP_NETWORKING=n` in `conf/network-off.conf`. Keep the existing board overlay (including PWM/GPIO and explicit Ethernet enablement), and create `boards/network-off.overlay`:

```dts
&mac { status = "disabled"; };
&mdio { status = "disabled"; };
&eth_phy { status = "disabled"; };
```

Select the software fragment through `EXTRA_CONF_FILE` and the optional off overlay through `EXTRA_DTC_OVERLAY_FILE`. The latter is applied after the regular overlay. Example build invocations from the application directory (these are integration commands, not inspection commands):

```powershell
west build -b nucleo_h563zi -d build/network-on -p always -- -DEXTRA_CONF_FILE=conf/network-on.conf
west build -b nucleo_h563zi -d build/network-off -p always -- -DEXTRA_CONF_FILE=conf/network-off.conf -DEXTRA_DTC_OVERLAY_FILE=boards/network-off.overlay
```

Use separate build directories to avoid cached settings leaking between profiles. VS Code build configurations can carry the same CMake arguments. Do not leave `CONFIG_NET_TCP=y`, `CONFIG_NET_DHCPV4=y` or other network-only assignments in the common configuration when using the off profile. If a shell is needed independently, keep only its general configuration in the common file. These commands are proposed, not tested in the current workspace.

## 8. Integration sequence and acceptance criteria

1. Append the explicit Ethernet overlay and native networking settings.
2. Perform a pristine build. Resolve configuration errors before proceeding.
3. Create the network manager, enable APP_NETWORKING and add the conditional CMake entry.
4. Connect the board RJ45 port to a DHCP-enabled LAN. Confirm link, DHCP lease and ICMP connectivity.
5. Implement TCP client/server, then MQTT temperature telemetry and remote PWM control.
6. Integrate internal messaging using queues and later Zbus/SMF.

**Current status:** Hardware definitions and driver selection rules are documented. The latest build failed during CMake regeneration; the underlying diagnostic was not supplied. DHCP, TCP and MQTT operation are not yet confirmed. The configuration and code above are the recommended integration baseline, not a record of successful testing.

## 9. Project ownership and next milestones

```text
applications/iot-edge/
├── boards/nucleo_h563zi.overlay  # Explicit hardware intent
├── Kconfig                     # Application feature definitions
├── prj.conf                    # Selected software features
├── CMakeLists.txt              # Conditional application sources
├── include/network_manager.h   # Proposed public API
├── src/network/network_manager.c # Proposed implementation
└── docs/ethernet.md            # This integration guide
```

The application owns its overlay and feature policy; upstream Zephyr owns the board definitions and Ethernet driver. Avoid modifying upstream board or driver sources merely to enable an existing peripheral. This keeps the project portable across Zephyr updates.

The initial acceptance criteria are a successful build, a working Ethernet link, a DHCP lease and bidirectional IP connectivity. The subsequent TCP exercise will establish client/server socket behavior. MQTT will then publish die-temperature telemetry and subscribe to PWM commands. Internal queues and Zbus will decouple producers and consumers, and SMF can model connection/reconnection states. Cellular PPP or USB host integration will require explicit interface selection rather than assuming the default interface is Ethernet.

The existing PWM and temperature functionality should continue working when networking is disabled. No TCP, MQTT, Zbus or SMF implementation is claimed in this document.

Suggested commit after successful integration: `feat: add Ethernet networking and DHCP support`.

## 10. Network behavior: from cable to application message

When the RJ45 cable is connected to a DHCP-enabled switch/router, the PHY negotiates the link. The MAC and driver must be initialized and the interface administratively up. The DHCP client broadcasts its initial discovery because it does not yet have a usable address. Once the lease is bound, local communication can use ARP to resolve a next-hop IPv4 address to a MAC address. For a remote subnet, the next hop is normally the default gateway. DNS is needed only when resolving names, not when connecting to a known numeric address.

For TCP, the client creates a stream socket and connects to a listening server. The server binds a local address/port, listens and accepts connections. TCP establishes a reliable ordered stream, but a successful `send()` does not prove that the remote application processed the message. Handle partial sends/receives, timeouts and connection closure. A TCP connection is not a message queue. MQTT adds topic-based messaging and protocol framing; a broker is required, and application code must handle connection maintenance and reconnection. These are future exercises, not completed code.

The network manager should eventually expose persistent readiness state, with separate states for physical link, IPv4 availability and broker connection. Temperature sampling and PWM control should remain independent of networking. A queue or Zbus channel can carry telemetry and commands between modules, avoiding direct coupling of sensor/PWM code to socket callbacks. SMF can represent connection state transitions. When cellular interfaces are introduced, explicitly choose the intended interface and routing policy rather than assuming the default interface is Ethernet.

## 11. Integration safeguards and completion checklist

- [ ] Keep the existing GPIO, UART, sensor and PWM configuration intact.
- [ ] Enable the MAC, MDIO and PHY in the application overlay.
- [ ] Enable native Zephyr networking and IPv4/DHCP dependencies.
- [ ] Build successfully before adding application networking sources.
- [ ] Create the manager source and header before enabling its CMake entry.
- [ ] Register persistent event callback storage before starting DHCP.
- [ ] Confirm physical link, address acquisition and local IP connectivity.
- [ ] Confirm networking-off build retains existing non-network functionality.
- [ ] Implement and test TCP, then MQTT, separately.

A failed Ninja regeneration message is a consequence, not a root-cause diagnosis. The current session did not provide the first CMake/Kconfig error. Possible configuration failures include assigning a symbol with unmet dependencies or adding a missing source file to CMake, but neither is confirmed. A pristine build after configuration changes is appropriate; it cannot repair an invalid configuration by itself. No successful build or runtime test is claimed here.

## References

- [Zephyr v4.3.0 board DTS](https://github.com/zephyrproject-rtos/zephyr/blob/v4.3.0/boards/st/nucleo_h563zi/nucleo_h563zi.dts)
- [Devicetree documentation](https://docs.zephyrproject.org/4.3.0/build/dts/index.html)
- [Networking documentation](https://docs.zephyrproject.org/4.3.0/connectivity/networking/index.html)
