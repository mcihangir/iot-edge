# 12 — USB Host

**Project:** IoT-Edge · STM32 NUCLEO-H563ZI · Zephyr v4.5.0 · SDK 1.0.1  
**Updated:** 2026-12-14  
**Scope:** USB host infrastructure, dependency integration, hardware configuration and STM32 HAL correction. Cellular class drivers and application integration are described in [13 — Cellular Modem Integration](13_cellular_modem_integration.md).

## 1. Components and source provenance

USB Host is not a single driver. The host stack enumerates devices and manages classes; the controller driver executes transfers on the MCU peripheral; STM32 HAL provides low-level hardware operations. The Vendor Serial and CDC-ECM classes use the same controller independently.

| Component | Origin / how integrated | Main location | Local changes |
|---|---|---|---|
| USB Host Stack | Already present in Zephyr v4.5.0; no replacement stack imported | `subsys/usb/host/` | Class build registration and imported ECM prerequisites |
| STM32 USB Host Controller (UHC) | [Zephyr PR #125381](https://github.com/zephyrproject-rtos/zephyr/pull/125381); transferred from earlier POC | `drivers/usb/uhc/uhc_stm32.c` | Build, Devicetree, disconnect gate and retry pacing |
| STM32 HAL HCD / LL USB | Existing `hal_stm32` dependency at `c9550199` | `stm32cube/stm32h5xx/drivers/src/` | DRD_FS OUT PID, unmapped channel and IN buffer guards in HCD. LL USB unchanged |
| USB Vendor Serial | [Zephyr PR #99173](https://github.com/zephyrproject-rtos/zephyr/pull/99173); transferred from POC | `subsys/usb/host/class/usbh_vendor_serial.c` | Telit filters, AT interface selection, transfer API adaptation, RX resubmit error reporting |
| CDC-ECM | [Zephyr PR #100289](https://github.com/zephyrproject-rtos/zephyr/pull/100289); three cherry-picks | `subsys/usb/host/class/usbh_cdc_ecm.c` | Ethernet API adaptation, Telit IAD match, multicast fallback, RX pool/ownership changes |
| Application | IoT-Edge | `src/connectivity/cellular/`, `src/shell/` | Modem lifecycle and AT path; native network stack for ECM |

![USB host architecture](assets/usb_host/architecture.svg)

The PR identifiers and POC revisions below come from the local integration history and earlier project documentation. The PRs' current upstream merge status has not been independently checked. The final workspace is a locally modified release, not a clean upstream v4.5.0 checkout.

## 2. Workspace and revision history

```text
zephyrproject/
├── manifest/west.yml
├── deps/
│   ├── zephyr/                 # feature/usb-host
│   └── modules/hal/stm32/       # existing STM32Cube dependency
└── applications/iot-edge/      # feature/cellular-modem
```

The original v4.3.0 manifest was migrated to v4.5.0, and the SDK to 1.0.1. The temporary `zephyr-usbh` POC used a newer development snapshot. The production workspace received selected files and integration hunks rather than a wholesale RTOS replacement. The HTTP transaction API was also adapted in the application for the release migration.

| Local Zephyr revision | Purpose |
|---|---|
| `41d10b59730` | v4.5.0 baseline |
| `fc5c4f7767c` | STM32 UHC and Vendor Serial integration (12 files) |
| `978a90ef13a` | USB string descriptor helpers; cherry-pick of `52aea71cff6` |
| `11a85577446` | CDC notification structures; cherry-pick of `54b5d04427d` |
| `7575a57773b` | CDC-ECM host class; cherry-pick of `764cd564af0` |
| Working tree | ECM and serial lifetime, UART backend, UHC disconnect handling |

![Integration history](assets/usb_host/integration_history.svg)

### 2.1. Earlier POC provenance

| Source | Recorded POC revision | Purpose |
|---|---|---|
| PR #125381 | `18f54d107a4` | DRD Devicetree binding and H5 node |
| PR #125381 | `99ecc4a9f4c` | STM32 UHC implementation and build integration |
| PR #125381 | `1c4772ed5bc` | NUCLEO-H563ZI host support |
| PR #125381 | `f66a1e73ed263082ca91aac9a11b5fa2e0868e4e` | Sample host configuration and PG6 overlay |
| PR #99173 | `a61f009efff4f4b63167ed83c1b2112fab566e1e` | Vendor Serial class in POC |

The STM32 UHC source carries Hamza Bahri's copyright; Vendor Serial carries Linumiz's copyright. Preserve copyright and SPDX headers. The temporary HAL revision was `2fd0502d`; the target retains `c9550199` with two HCD changes.

### 2.2. Initial integration file inventory

Paths relative to `deps/zephyr/`. Five files added, seven modified, as verified by the diff between `41d10b59730` and `fc5c4f7767c`.

| Path | Action |
|---|---|
| `drivers/usb/uhc/uhc_stm32.c` | Add |
| `drivers/usb/uhc/Kconfig.stm32` | Add |
| `dts/bindings/usb/st,stm32-usb-drd.yaml` | Add |
| `subsys/usb/host/class/usbh_vendor_serial.c` | Add |
| `subsys/usb/host/class/Kconfig.vendor_serial` | Add |
| `drivers/usb/uhc/CMakeLists.txt` | Modify |
| `drivers/usb/uhc/Kconfig` | Modify |
| `dts/arm/st/h5/stm32h5.dtsi` | Modify |
| `boards/st/nucleo_h563zi/nucleo_h563zi-common.dtsi` | Modify |
| `boards/st/nucleo_h563zi/nucleo_h563zi.yaml` | Modify |
| `subsys/usb/host/CMakeLists.txt` | Modify |
| `subsys/usb/host/class/Kconfig` | Modify |

The ECM driver and its two prerequisite commits are additional to these 12 files. To obtain their exact file inventory without changing the repository:

```powershell
git -C "$z" diff --name-status fc5c4f7767c 7575a57773b
```

## 3. Hardware, Devicetree and configuration

The NUCLEO USB USER connector is the USB host port; ST-LINK VCOM remains the application console. The STM32H563 uses USB_DRD_FS, with full-speed signaling at 12 Mbit/s (not application throughput). The UHC driver supports control, bulk and interrupt transfers, not isochronous transfers.

The existing SoC USB node was extended with a second compatible string:

```dts
compatible = "st,stm32-usb-drd", "st,stm32-usb";
```

The new binding includes `st,stm32-usb.yaml`. The board adds the `zephyr_uhc0` label to the existing USB node and advertises `usbh` capability. The device-compatible fallback remains, but USB Device mode has not been regression-tested and simultaneous host/device use of this physical controller is not supported by this application configuration.

Application overlay (`boards/nucleo_h563zi.overlay`):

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

PG6 enables host VBUS. Verify the board power jumpers, EVB supply and current capability. Do not connect a competing VBUS source or reuse this host overlay unchanged in USB Device mode.

```ini
CONFIG_USB_HOST_STACK=y
CONFIG_USBH_VENDOR_SERIAL=y
CONFIG_USBH_CDC_ECM_CLASS=y
CONFIG_USBH_SHELL=y
CONFIG_USBH_LOG_LEVEL_INF=y
CONFIG_USBH_CDC_ECM_LOG_LEVEL_INF=y
```

`UHC_STM32` is selected by its enabled Devicetree compatible and UHC Kconfig; it selects STM32 HAL HCD, LL USB, events, pinctrl and common STM32 USB support. Check the generated `.config`, rather than assuming all Kconfig dependencies resolved.

## 4. Host controller execution model

![Enumeration and class binding](assets/usb_host/enumeration.svg)

`USBH_CONTROLLER_DEFINE(host_ctx, DEVICE_DT_GET(DT_NODELABEL(zephyr_uhc0)))` binds the host context to the controller. The application worker invokes `usbh_init()` and `usbh_enable()`. The controller initializes clocks, USB power, pinctrl, HAL HCD and IRQ handling.

The controller driver uses an event-driven cooperative worker (default priority 2, stack 2048 bytes). HAL ISR callbacks post event bits; the worker starts queued transfers and handles completions. Control transfers use a serialized EP0 channel pair, and data channels retain endpoint toggle state across transfers. Connect/disconnect debounce defaults to 200 ms. Recoverable OUT NAKs and interrupt IN NAKs are scheduled for delayed retry; bulk/control IN generally rely on the hardware's retry behavior. The port reset has a 100 ms recovery delay. These values originate in the imported controller code, not a new application polling loop.

## 5. STM32 HAL correction: multi-packet OUT transfers

**File:** `deps/modules/hal/stm32/stm32cube/stm32h5xx/drivers/src/stm32h5xx_hal_hcd.c`  
**Function:** `HCD_HC_OUT_IRQHandler()` in the USB_DRD_FS path.

The observed symptom was that short transfers to the modem gateway worked, while longer Ethernet frames and DHCP failed. The HCD ACK handler toggled `toggle_out` but the next packet's `data_pid` could remain stale. The next packet is started directly with `USB_HC_StartXfer()` rather than passing through `HAL_HCD_HC_SubmitRequest()` again. The LL path uses `data_pid` when programming the data toggle. A duplicate PID can cause the receiver to ACK but discard a packet as a duplicate.

![DATA PID correction](assets/usb_host/data_pid.svg)

The reviewed local change replaces the single-line toggle update with a toggle plus explicit PID synchronization:

```c
if ((hhcd->hc[ch_num & 0xFU].ep_type == EP_TYPE_BULK) ||
    (hhcd->hc[ch_num & 0xFU].ep_type == EP_TYPE_INTR))
{
    hhcd->hc[ch_num & 0xFU].toggle_out ^= 1U;
    hhcd->hc[ch_num & 0xFU].data_pid =
        hhcd->hc[ch_num & 0xFU].toggle_out ?
        HC_PID_DATA1 : HC_PID_DATA0;
}
```

The change is in the existing HAL, not a HAL version replacement. Control-transfer logic is not intentionally modified. After the correction, larger ICMP transfers, DHCP, DNS and an external TCP connection were observed working. This is strong functional evidence for the corrected path, not a proof for every transfer type or device.

A separate possible issue remains in the imported UHC driver: a software OUT NAK retry may restart the whole buffer after some bytes have already been accepted. This is not the DATA PID defect and has not been reproduced or corrected.

## 6. Disconnect and interrupt safety

The same device address and endpoint numbers can recur after reconnection. The USB class checks the actual transfer slot and its session before using the attached device. The controller must independently protect its hardware mapping because interrupt processing occurs before the class callback.

```mermaid
sequenceDiagram
    participant H as STM32 HAL
    participant U as UHC worker
    participant S as USB host
    participant C as Serial and ECM
    H->>U: Disconnect ISR clears online and halts channels
    Note over H,U: Debounce delays notification, admission is closed
    U->>U: Cancel retries and release channel bindings
    U->>S: Return outstanding requests with ECONNRESET
    U->>S: Report device removal
    S->>C: Deliver completions and release old session
    opt Stable reconnect
        U->>S: Report connection after removal
        S->>C: Probe classes with fresh transfers
    end
```

### HAL guards

A pending transaction may have no logical channel after teardown. HAL can return `0xFF`. Masking this value to four bits would select slot 15. Patch 12 checks the sentinel first in both IN and OUT handlers, disables the affected direction and clears the interrupt condition. No completion is attributed to an unknown owner. On the single-buffer IN path, non-empty data requires a valid pointer and enough remaining length before the PMA copy. Invalid input reports a transfer error. Zero-length status packets remain legal.

### Controller admission and timing

Patch 13 separates the immediate disconnect edge from the debounced removal event. The ISR clears `online` and halts physical channels. Enqueue rejects offline work with `-ENODEV`. Short IRQ-protected sections cover HAL channel open, submission and cancellation register access. The worker processes removal before a simultaneous settled reconnect and handles cancellations before channel events.

After a terminal data IN error, the failed request returns to its owner. The next IN request on the channel waits 10 ms using the existing delayed work. The delay does not apply to normal successful traffic. It limits rapid class resubmission during unplug. It does not guarantee recovery from persistent errors. No new thread or heap-backed retry queue was introduced.

### Reproduction and limits

The companion `patches.zip` contains 14 numbered patches and a manifest. HAL takes 08 and 12. Zephyr takes the remaining files, including the async modem backend under `subsys/modem/backends/`. Use the package README for exact export and clean installation. Keep the original dependency repositories until an exact export succeeds. See [fault addresses and acceptance tests](15_usb_validation.md) and [class ownership](13_cellular_modem_integration.md).
