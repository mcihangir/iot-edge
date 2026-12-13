# Telit USB Host / AT / CDC-ECM dependency patches

Target: STM32 NUCLEO-H563ZI, Zephyr v4.5.0, SDK 1.0.1, Telit LE910C4-WWX (M0F.503008), USB composition 1,1.

## Complete package

A complete package contains all eight numbered patches and manifest.json. The exporter package does not: patches 03–05 must be exported from the original local Git objects. Run `export_patches.ps1` on the original reviewed workspace. It writes a new archive under Downloads without overwriting an existing archive. The exporter checks the reviewed source hashes, exact ancestry, and applies the complete patch series to temporary Git indexes; the resulting tree hashes must equal those of the original working trees. It does not change checked-out files or create commits. Git may write objects to its local object store.

## Installation (on a fresh workspace)

1. Install the original base Zephyr and HAL revisions (exact hashes in manifest.json) using the project manifest and normal west workflow before patching. Do not run west update over patched dependencies without preserving them.
2. Extract the complete `patches` directory under `applications/iot-edge`.
3. From the application directory execute `powershell -NoProfile -ExecutionPolicy Bypass -File .\patches\apply_patches.ps1 -CheckOnly` (optional preflight).
4. Execute `powershell -NoProfile -ExecutionPolicy Bypass -File .\patches\apply_patches.ps1`.

The script checks the manifest and SHA256, verifies both repositories before modifying either, creates separate local branches, applies the ordered patches using git apply --index, verifies the target trees, and leaves the changes staged for review/commit. No automatic fetch, reset, clean, commit, build or flash. Exact already-applied target trees are skipped. Unexpected base revisions, local changes or branch conflicts stop the run. If an application operation fails after preflight, the script stops and preserves the partial state for inspection; it does not automatically roll back. The script does not run west update or install the SDK. The application code and its manifest are separately maintained in the application repository.

## Patch order

| File | Source / scope |
|---|---|
| 01_stm32_usb_host.patch | Local fc5c4f7767c, STM32 UHC, DTS, board support; PR #125381 |
| 02_usb_vendor_serial.patch | Local fc5c4f7767c, vendor serial class and build integration; PR #99173, including local RX resubmit log |
| 03_usb_string_descriptor.patch | Local 978a90ef13a (original 52aea71cff6) |
| 04_usb_cdc_notifications.patch | Local 11a85577446 (original 54b5d04427d) |
| 05_usb_cdc_ecm.patch | Local 7575a57773b (original 764cd564af0); PR #100289 |
| 06_telit_ecm_compatibility.patch | Local ECM compatibility, RX ownership and buffer sizing |
| 07_usb_ecm_lifecycle_fix.patch | Detach interrupt and bulk IN references before free |
| 08_stm32_hal_data_pid_fix.patch | HAL DRD_FS multi-packet OUT PID synchronization |

Zephyr base: 41d10b59730 (v4.5.0). HAL base: c9550199186236d610092f4005f8c9bae2a6bfcf. The package preserves the reviewed code including the cosmetic whitespace/indentation in the ECM release hunk; do not normalize it before export. No DNS diagnostic or DNS recovery change is included. Local provenance is recorded; upstream merge status is not asserted.

## Validation boundary

Working target: AT, ECM, DHCP, larger local ping, MQTT normal boot and direct external TCP following hotplug. Two hotplug cycles did not reproduce the previous Bus Fault; not a stress test or proof of race freedom. DNS after hotplug remains unresolved. The exporter performs source-tree equivalence checks, not hardware testing. Windows PowerShell execution and restored-workspace build/flash must be verified on the user's machine.
