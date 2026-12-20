# 23. Firmware update control

Target: NUCLEO-H563ZI, Zephyr 4.5.0, MCUboot 2.5.0, single image pair, swap using offset.
This is a trusted development console. Disable APP_DFU_SHELL for untrusted deployments.
Keep CONFIG_APP_DFU_MANAGER for callers that need the C interface.

## Ownership and execution

Shell handlers format output. The manager calls Zephyr and MCUboot synchronously in the
calling thread. It allocates no heap, creates no worker, and keeps one atomic busy flag.
A concurrent manager call returns -EBUSY immediately. The guard covers manager calls only.
Flash driver latency, reset and contention with other flash users still require board tests.
Do not invoke from ISRs, network callbacks or the system workqueue. Do not reset while
settings are being saved or while a probe or another writer is programming flash.

The input is a complete signed MCUboot image already staged in Slot 1 with a clean trailer.
HTTP, MQTT, TCP and UART are possible future transports. A future receiver must own Slot 1
exclusively during transfer, block test and reset during writes, and validate completion,
length and digest before handing over. Reconstruct a delta into a complete signed image first.
Never stage over the rollback image while a trial is running. No receiver, automatic
confirmation, image erase, download, delta decoder or remote command is enabled here.

## Commands

| Command | Behavior |
| --- | --- |
| dfu status | Reads the running header, confirmation, next swap and optional secondary header. |
| dfu test | Requires NONE, confirmed primary, plausible secondary header and unset secondary flags. Requests TEST and checks readback. No reset. |
| dfu confirm | Accepts a running unconfirmed REVERT trial with good primary magic and copy_done set. Checks readback. Already confirmed is a no-op. |
| dfu reboot | Immediate cold reset. Every service stops. No trailer writes or automatic confirmation. |

Slot 1 can contain the previous image. A readable header does not prove package completeness,
signature validity or freshness. Sizes are payload bytes. Zephyr handles the variable Slot 1
offset in boot_read_bank_header. A false confirmation result may also indicate a read error.
If a write or readback fails, inspect status and logs before any reset or retry. A partial
write may already have changed the next boot action. MCUboot validates images at boot.

## Board acceptance (pending)

1. Merge the ZIP contents into the application root. Keep the existing dependencies and
   development signing key. Run from the activated workspace in the application directory.

   ~~~cmd
   west build -p always -b nucleo_h563zi --sysbuild -d build/primary .
   python tools/check_mcuboot.py build/primary
   ~~~

2. Inspect RAM, flash and warnings. Verify the application .config has APP_DFU_MANAGER,
   APP_DFU_SHELL, MCUBOOT_IMG_MANAGER and MCUBOOT_BOOTLOADER_MODE_SWAP_USING_OFFSET
   enabled and MCUBOOT_BOOT_MAX_ALIGN=16 matching the loader. Follow [21](21_mcuboot_sysbuild.md)
   to install the new baseline containing these commands. The archive preserves VERSION.
3. Run dfu status. Record the baseline version and NONE. Verify normal configuration,
   USB, network, MQTT and TCP behavior. Check shell stack headroom under load.
4. Build a distinguishable newer version with the same commands. Follow [22](22_mcuboot_rollback.md)
   for **staging only** on the recorded layout. Use a clean secondary slot, the signed BIN
   and a verified transfer. Do not write magic manually, install the candidate as primary,
   or erase the chip. Stop on unexpected state.
5. Run dfu status, dfu test, dfu status. Expect TEST. A second test and premature confirm
   should fail. Run dfu reboot and inspect UART. Expect the new version and REVERT.
6. For rollback, run dfu reboot without confirmation. Verify the original version.
   Prepare a clean secondary again, stage the candidate and repeat step 5.
7. For acceptance, check device health, run dfu confirm, then dfu status. Expect confirmed
   and NONE. Verify the new version through two resets and check NVS and service recovery.

Host tests: python tests/dfu/run.py on Linux with GCC and sanitizers. Optionally set
DFU_MCUBOOT_HEADER to the Zephyr include/zephyr/dfu/mcuboot.h file. The mocked reset
returns deliberately to exercise the error path. No physical flash or swap is simulated.
