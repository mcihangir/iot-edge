# 22. Test upgrade and automatic rollback

**Board record · 20 December 2026 · NUCLEO-H563ZI · branch feature/mcuboot-sysbuild**

The board booted the signed v0.2.0 trial and returned to v0.1.0 on the next reset without another download. The trial intentionally omitted confirmation. This exercise used the ST-LINK debug probe. No network or UART firmware transfer was involved.

![Observed boot sequence and future confirmation path](assets/mcuboot/rollback.svg)

[Editable DOT source](assets/mcuboot/rollback.dot) · [Build and addresses](21_mcuboot_sysbuild.md)

## What the UART log established

| Stage | MCUboot evidence | Result |
|---|---|---|
| After staging only | Secondary magic unset, swap none | v0.1.0 continued to run. The log alone could not verify Slot 1 contents. |
| Test request | Secondary magic good, swap test, starting swap using offset algorithm | MCUboot selected v0.2.0. The app printed v0.2.0. |
| Trial running | Swap revert appeared before the jump to v0.2.0 | Revert was pending. The trial had not yet been undone. |
| Following reset | Primary copy_done=0x1 and image_ok=0x3, swap revert, then swap none | MCUboot selected v0.1.0. The old application printed its hard-coded v0.0 banner. |

The MQTT and TCP configuration records were restored at both trial and revert boots (253 and 109 bytes). This confirms successful reads of those records. It does not establish byte-for-byte equality of the entire NVS region or successful network connections. The 52 ms application timestamp excludes MCUboot.

## Reproducing the original bench experiment

Use only on the recorded layout with a backup, a working primary, no pending swap, a clean secondary slot and the same development signing key. The commands below document the first trial. After a revert, inspect or prepare the secondary slot and trailer before another trial. Do not assume the returned slot is empty. Do not erase the entire chip.

1. Change VERSION_MINOR from 1 to 2 in VERSION. Run a pristine Sysbuild in build/primary. Keep Play unused. Open UART before programming because pyOCD can reset the board.
2. Check the build as described in chapter 21. Verify v0.2.0 in the signed BIN header. The offset swap algorithm leaves the first 8 KiB of Slot 1 available for swap. Image data begins at 0x08102000.
3. Stage the unpadded BIN. The signed HEX carries primary addresses and would overwrite Slot 0.

```powershell
python ../../deps/bootloader/mcuboot/scripts/imgtool.py dumpinfo build/primary/iot-edge/zephyr/zephyr.signed.bin
pyocd load -t stm32h563zitx -e sector -a 0x08102000 build/primary/iot-edge/zephyr/zephyr.signed.bin
```

4. Observe a normal boot of v0.1.0. Check the probe's successful write before requesting the trial. The recorded experiment wrote only a request marker, leaving image_ok unset. The following marker matches boot_img_magic in the reference MCUboot ELF. It depends on the 16-byte alignment and little-endian target.
5. The secondary slot ends at 0x081F0000 exclusive. The final 16 bytes start at 0x081EFFF0. Sector programming can erase 0x081EE000 through 0x081EFFFF. Only use this bench shortcut if that sector is disposable and the staged image does not reach it. Never use it during a pending swap or to confirm an image.

```powershell
$magic = [byte[]](0x10,0x00,0x2D,0xE1,0x5D,0x29,0x41,0x0B,0x8D,0x77,0x67,0x9C,0x11,0x0F,0x1F,0x8A)
[System.IO.File]::WriteAllBytes("$PWD\build\primary\magic.bin", $magic)
pyocd load -t stm32h563zitx -e sector -a 0x081EFFF0 build/primary/magic.bin
```

6. Let the board complete the swap on stable power. If the probe did not reset it, reset once. Wait for the v0.2.0 application banner. Only then reset once more to exercise revert. Capture the MCUboot image version at both boots.

## Next experiment

The last recorded active image is v0.1.0. Retain v0.2.0 as the tested source version until preparing a new candidate. Future work includes a shell interface for status, test and confirmation using the Zephyr MCUboot APIs. Confirm only after local health checks. Verify that a confirmed trial survives two resets. Production signing, interrupted-write recovery, remote FOTA and delta updates remain open.
