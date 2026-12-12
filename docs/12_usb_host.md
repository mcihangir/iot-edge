# 12 — USB Host

**Project:** IoT-Edge · Zephyr v4.5.0 · STM32 NUCLEO-H563ZI · SDK 1.0.1  
**Date:** 2026-12-11  
**Status:** USB enumeration and manual AT commands passed in the earlier USB proof of concept (POC). Twelve Zephyr source files have been transferred to the v4.5.0 workspace; integrated USB build and target validation remain pending.

## 1. Purpose and scope

The NUCLEO acts as USB host, and the Telit LE910C4-WWX ThreadX module acts as a USB device. The immediate objective is native USB AT access without a second hardware UART. A future CDC-ECM interface will carry IP traffic independently of the AT interface. USB host support, USB class support and cellular connection management are separate layers.

![USB Host architecture](assets/usb_host/architecture.svg)

| Layer | Responsibility |
|---|---|
| USB Host core (`subsys/usb/host/`) | Device enumeration, configuration, interface matching and transfer management |
| USB Host Controller (UHC) | Host controller abstraction and hardware transfer execution |
| STM32 UHC (`drivers/usb/uhc/uhc_stm32.c`) | Adapts Zephyr UHC operations to STM32 USB_DRD_FS hardware and STM32 HAL HCD |
| STM32 HAL HCD (`hal_stm32`) | Low-level peripheral operations, channels and interrupts |
| Vendor Serial class | Claims the selected vendor-specific interface, discovers bulk endpoints and exposes an asynchronous UART device |
| Application | Uses the virtual UART via Modem Pipe; see [13](13_cellular_modem_integration.md) |

USB device mode (UDC) is not the same as host mode (UHC). The host supplies VBUS and initiates transfers. The target is full-speed USB (12 Mbit/s signaling, not application throughput); it is not a high-speed host. A successful AT transfer does not validate ECM or peak network throughput.

## 2. Workspace and migration baseline

The existing Workbench workspace is retained:

```text
C:/Data/Projects/zephyr/
├── zephyr-sdk-1.0.1/
└── zephyrproject/
    ├── manifest/west.yml
    ├── deps/zephyr/
    ├── deps/modules/hal/stm32/
    └── applications/iot-edge/
```

The manifest revision was changed from `v4.3.0` to `v4.5.0` and `west update` completed. The SDK was registered at the new path and selected in Workbench. The application's HTTP transaction status API was migrated. Build, boot, restored NVS records, DHCP and browser access were observed before USB integration. TCP/MQTT connectivity and HTTP PUT regression were not established by those logs.

The temporary `zephyr-usbh` workspace used a later development snapshot plus USB patches. It is not identical to the released v4.5.0 base. Existing files were patched selectively instead of overwritten wholesale. The final target still describes itself as v4.5.0 with local changes.

## 3. Upstream patch provenance

| Patch | Local POC commit | Purpose |
|---|---|---|
| [PR #125381](https://github.com/zephyrproject-rtos/zephyr/pull/125381) | `18f54d107a4` | STM32 USB DRD Devicetree binding and H5 node |
| Same PR | `99ecc4a9f4c` | STM32 UHC implementation and build integration |
| Same PR | `1c4772ed5bc` | NUCLEO-H563ZI host support |
| Same PR | `f66a1e73ed263082ca91aac9a11b5fa2e0868e4e` | USB shell sample host configuration/PG6 overlay |
| [PR #99173](https://github.com/zephyrproject-rtos/zephyr/pull/99173) | `a61f009efff4f4b63167ed83c1b2112fab566e1e` | Vendor-specific serial class (local cherry-pick of vendor serial commit) |

STM32 commits are attributed to the PR contributors; the reported sample commit is by Hamza Bahri. The vendor serial commit is by Girinandha Manivelpandiyan (Linumiz). The final Telit adaptations were local working-tree edits, not a separate committed upstream driver. Preserve original copyright and SPDX notices. PR merge status is not asserted here.

### 3.1. Transferred files

Paths below are relative to `zephyrproject/deps/zephyr/`.

| File | Action |
|---|---|
| `drivers/usb/uhc/uhc_stm32.c` | Copy new controller driver |
| `drivers/usb/uhc/Kconfig.stm32` | Copy new configuration |
| `dts/bindings/usb/st,stm32-usb-drd.yaml` | Copy new binding |
| `subsys/usb/host/class/usbh_vendor_serial.c` | Copy edited vendor class |
| `subsys/usb/host/class/Kconfig.vendor_serial` | Copy new configuration |
| `drivers/usb/uhc/CMakeLists.txt` | Apply controller build changes |
| `drivers/usb/uhc/Kconfig` | Apply controller Kconfig changes |
| `dts/arm/st/h5/stm32h5.dtsi` | Apply SoC USB node changes |
| `boards/st/nucleo_h563zi/nucleo_h563zi-common.dtsi` | Apply board host changes |
| `boards/st/nucleo_h563zi/nucleo_h563zi.yaml` | Apply board capability changes |
| `subsys/usb/host/CMakeLists.txt` | Add vendor class build selection |
| `subsys/usb/host/class/Kconfig` | Source vendor class Kconfig |

The sample `.conf` and `.overlay` files were not copied to the RTOS samples directory. Required configuration was integrated in the application instead. `git apply --check` and `git apply` completed without errors; target `git status --short` reported exactly five new and seven modified files. This verifies the file transfer, not runtime compatibility.

The temporary HAL revision was `2fd0502d`; the target v4.5.0 HAL revision is `c9550199`. Temporary HAL status was clean. The target HAL is retained unless build or runtime evidence requires a specific change.

## 4. Devicetree, hardware and Kconfig

![Host enumeration and configuration](assets/usb_host/enumeration.svg)

The controller is selected through `DT_NODELABEL(zephyr_uhc0)` and instantiated using `USBH_CONTROLLER_DEFINE`. SoC binding, board node and Kconfig select the controller driver. The application overlay enables VBUS on PG6:

```dts
&gpiog {
    usb-vbus-en {
        gpio-hog;
        gpios = <6 GPIO_ACTIVE_HIGH>;
        output-high;
        line-name = "usb-vbus-en";
    };
};
```

This is a host-only power configuration. Use the NUCLEO USB USER connector for the modem and the ST-LINK connector for console/debug. Verify the board's power jumpers and available current; power the modem EVB as specified by its hardware documentation. Do not connect a competing USB VBUS source to the host-powered connector. Do not reuse this overlay unchanged in device mode.

```ini
CONFIG_USB_HOST_STACK=y
CONFIG_USBH_VENDOR_SERIAL=y
CONFIG_UART_ASYNC_API=y
```

Check the generated `.config` for actual selections and controller availability. Do not disable the IoT-Edge Shell or claim the existing console via `uart_pipe_register()`.

## 5. Vendor-specific USB Serial adaptation

The vendor class is not CDC-ACM. Telit exposes vendor-specific USB interfaces; matching the device alone is insufficient because several interfaces may have bulk endpoints. The driver must claim the correct interface and expose `usbh_vs_0` with the Zephyr asynchronous UART API. Bulk IN carries modem responses toward the host; bulk OUT carries commands toward the modem.

### 5.1. Telit identification and interface selection

| USB mode observed in the POC | VID:PID | Interface composition |
|---|---|---|
| `#USBCFG: 0,1` | `1BC7:1031` | DIAG, primary AT, secondary AT, RMNET |
| `#USBCFG: 1,1` | `1BC7:1033` | DIAG, primary AT, secondary AT, ECM (five interfaces including ECM pair) |

Primary AT interface is interface 1 in both tested compositions. In the 1031 descriptor capture the primary AT bulk endpoints were IN `0x83` and OUT `0x02`; the secondary AT interface was interface 2. Endpoint discovery remains descriptor-driven rather than hard-coding these addresses. Do not claim DIAG or RMNET as AT ports. The second parameter of `#USBCFG` is not interpreted here.

The Telit filter uses VID/PID plus class/subclass/protocol `FF/FF/FF`, with `USBH_CLASS_MATCH_VID_PID | USBH_CLASS_MATCH_CODE_TRIPLE`. The POC was extended from PID 1031 to PID 1033, with a probe guard restricting both to interface 1. The earlier captured source showed only PID 1031; the later PID 1033 change and test are reported in the development session, not independently re-extracted from the final local working tree. Verify both entries in the transferred file.

```c
/* Intended primary AT interface guard for the two tested compositions. */
if (udev->dev_desc.idVendor == 0x1BC7 &&
    (udev->dev_desc.idProduct == 0x1031 ||
     udev->dev_desc.idProduct == 0x1033) && iface != 1) {
    return -ENODEV;
}
```

![Telit USB interfaces and ownership](assets/usb_host/telit_interfaces.svg)

### 5.2. Transfer API compatibility and observed issue

Four obsolete `usbh_xfer_free(udev, xfer)` calls were replaced with `(void)uhc_xfer_unref(xfer)` for the host API used in the POC. Buffer ownership/free operations remain separate; do not blindly double-free transfers or their buffers. Review allocation, cancellation and completion on the actual target revision.

The original console bridge forwarded characters individually. Closely spaced one-byte transfers resulted in repeated characters or malformed commands. Sending `AT\r` as one `modem_pipe_transmit()` call succeeded; whole-line buffering fixed the observed manual AT test. The root cause in the low-level transmit path was not proven. This workaround is retained in the new AT Client. Short or partial writes are treated as errors, not silently retried as entire commands.

## 6. Validation and known limits

POC evidence includes USB full-speed enumeration, successful `AT`, `AT+CGMR` (`M0F.503008`) and invalid-command `ERROR`, then PID 1033 enumeration after `AT#USBCFG=1`. A later AT attempt after USB reconnection failed until the NUCLEO was reset; `#USBCFG: 1,1` was then read successfully. No automatic reconnect implementation is established.

| Acceptance item | State |
|---|---|
| Prior USB POC: host enumeration, AT on primary interface | Passed in development session |
| Released v4.5.0 baseline: application boot and web page | Passed before USB integration |
| Twelve source files transferred | Confirmed by local status |
| Integrated USB build, flash and AT response | Pending |
| Detach/re-enumeration and recovery | Pending |
| Secondary AT/NMEA and CDC-ECM data plane | Pending |
| Ethernet/NVS/HTTP regression with USB enabled | Pending |

## 7. Maintenance and reproducibility

The imported driver changes are local to the Zephyr dependency repository. An application Git commit alone does not preserve them. Before deleting the temporary workspace, retain a reproducible patch or source archive of the target changes outside that directory (including the five untracked files); retain the manifest and exact baseline revision. `git diff` alone omits untracked files. No extra workspace or commit is required for a patch archive, but an untracked-file-aware export is essential. Future `west update` or clean checkout may conflict with or omit local modifications. Revalidate on any RTOS or HAL upgrade.

References: [Zephyr USB Host documentation](https://docs.zephyrproject.org/latest/connectivity/usb/host/usb_host.html), local PR commit output, POC source/logs and application overlay. The exact final transferred driver contents and integrated target build have not been independently verified by the documentation author.
