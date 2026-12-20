# 21. Build and boot IoT-Edge with MCUboot

**20 December 2026 · NUCLEO-H563ZI · MCUboot 2.5.0 · Zephyr v4.5.0-4-g7575a57773ba**

Workbench built and programmed both images through ST-LINK and pyOCD. The board ran v0.1.0, tested v0.2.0 and returned to v0.1.0. See the [rollback record](22_mcuboot_rollback.md) before installing another image.

## One build directory

Use the existing [workspace dependencies](../patches/mcuboot/README.md), SDK 1.0.1 and West 1.5.0. In Workbench for Zephyr, select **iot-edge → primary** and enable **Configure → Sysbuild → Enable**. Perform one **Pristine Build** after switching from a standalone build. Regular builds can reuse the directory.

The equivalent PowerShell commands from the workspace root are below. The first line is specific to the Windows installer used for this board.

```powershell
. "$env:USERPROFILE\.zinstaller\env.ps1"
Set-Location applications/iot-edge
west build -p always -b nucleo_h563zi --sysbuild -d build/primary .
python tools/check_mcuboot.py build/primary
```

For later incremental builds from the application directory use `west build -d build/primary`. The optional checker uses PyYAML and checks configuration, image locations and payload consistency. A signature check for the reference development key is separate.

```powershell
$m = "../../deps/bootloader/mcuboot"
python "$m/scripts/imgtool.py" verify -k "$m/root-rsa-2048.pem" build/primary/iot-edge/zephyr/zephyr.signed.bin
```

## Which file controls what?

| Input | Effect |
|---|---|
| `--sysbuild` | Selects Zephyr's multi-image build entry point. |
| `sysbuild.conf` in the application root | `SB_CONFIG_BOOTLOADER_MCUBOOT=y` adds MCUboot. |
| `prj.conf` | Configures the IoT-Edge image. |
| `sysbuild/mcuboot.conf` if present | Adds bootloader-specific options. The tested defaults already support slot validation and offset swap. |
| `VERSION` | Supplies the signed version and Zephyr's generated application version. The updated main log uses system_info_get()->app_version, shared with HTTP and telemetry. |

Inspect the generated .config files in build/primary under zephyr, mcuboot/zephyr and iot-edge/zephyr. The reference build selected RSA-2048, CONFIG_BOOT_VALIDATE_SLOT0=y, CONFIG_BOOT_SWAP_USING_OFFSET=y and CONFIG_MCUBOOT_BOOT_MAX_ALIGN=16. The sample RSA private key is publicly available. Use separate protected signing keys before deployment.

## Flash layout

![Flash map and image offsets](assets/mcuboot/layout.svg)

[Editable DOT source](assets/mcuboot/layout.dot)

The board file nucleo_h563zi-common.dtsi defines all partitions. The MCUboot app.overlay selects boot_partition. The board DTS selects slot0_partition for IoT-Edge. Both builds enable CONFIG_USE_DT_CODE_PARTITION. The app reserves 0x400 bytes before its vector table and 0x4150 bytes at the slot end. SRAM1 and RAM describe the same 256 KiB region.

| Reference build | Linker Flash used | Static RAM |
|---|---:|---:|
| Standalone v0.1.0 | 465,156 B | 242,164 B |
| Signed profile, app v0.1.0 before signing | 466,228 B | 242,164 B |
| MCUboot | 39,096 B | 33,392 B |

The two images run sequentially. The app has 19,980 bytes of unallocated linker RAM. Measure stack usage before adding transport buffers.

## Full installation versus trial update

Back up Flash and keep the backup private because NVS can contain credentials. Avoid mass erase. Use Workbench **Play** for a full installation. The recorded pyOCD run followed the order in build/primary/domains.yaml.

| Order | Relative to build/primary | Address |
|---|---|---|
| 1 | mcuboot/zephyr/zephyr.hex | 0x08000000 |
| 2 | iot-edge/zephyr/zephyr.signed.hex | 0x08010000 |

If the only target is primary/zephyr/zephyr.hex at the Flash base, stop and check the active build. It can replace MCUboot. For a trial, build only and stage the signed BIN as described in [chapter 22](22_mcuboot_rollback.md). Play replaces the running image and defeats the rollback experiment.
