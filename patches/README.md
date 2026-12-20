# IoT-Edge dependency restore kit · 16 December 2026

> **20 December 2026 · MCUboot** — [TF-PSA-Crypto and workspace setup](mcuboot/README.md) covers the separate manifest patch. The USB/HAL verifier checks only the original 14 patches.

NUCLEO-H563ZI · Telit LE910C4-WWX · native Zephyr Ethernet over USB CDC-ECM · USB Vendor Serial for AT.

**Scope.** This directory contains the dependency changes identified in the supplied snapshots. The application repository must separately retain its version of `modem_manager.c`, `at_client.c`, shell integration, config and `prj.conf`. There is no DNS workaround, automatic host reset or new route policy here. Keep the directory as a unit. Do not concatenate these patches or apply the HAL files under Zephyr.

## Which archive is this?

Read `provenance` in `manifest.json`. The source archive lacked 03–05 and a manifest. The distributed reconstruction includes all three patches. Chapter 9 helpers, CDC structures and build registration were inferred from the supplied post-import files. Reversing 07 and 06 recovered the ECM import body. These patches reproduce the supplied files in a local fixture. Their original Git diffs and any additional files in those commits require the original objects. The reconstructed manifest checks 12 target blobs. Only an export with both target tree IDs certifies the complete tracked trees against the original workspace.

## Verify an already patched workspace

From `applications/iot-edge` run the following read-only check. It uses the existing workspace layout under `deps`.

```powershell
python patches/dependency_patches.py verify ../..
```

This command verifies the 14 patch checksums and the 12 target files in the supplied manifest. It normalizes CRLF only for source comparison. Missing or different files produce a nonzero exit. Preserve local work and inspect the differences before deciding how to reconcile them. No patch is applied. A match covers the listed files only. Use the original Git workflow below for whole-tree comparison.

## Existing development workspace

**Do not reapply on the board development tree.** Before switching revisions, use the original branches to produce the authoritative offline copy. Run in the application directory with this package extracted as `patches`. Python 3.9+ and Git are required. The active Zephyr virtual environment is suitable.

```powershell
$root = 'C:\Data\Projects\zephyr\zephyrproject'
powershell -NoProfile -ExecutionPolicy Bypass -File .\patches\export_patches.ps1 -Root $root
```

Equivalent command on any platform with the same workspace layout is `python patches/dependency_patches.py export <workspace-root>`. Export validates the four local commits and both HEADs, regenerates 03–05 from Git, replays the series using temporary indexes and compares both complete trees with the tracked workspace including unstaged edits. Only an exact match writes `Downloads/patches-verified-*.zip`. An unexpected edit, missing object or non-ignored untracked file stops export. Inspect `git status --short` and preserve work. Do not reset the workspace to force a match. Git can write temporary objects. No branch, checkout or tracked file is changed by export.

## Fresh installation

Use the verified export when available. Start from clean repositories at Zephyr v4.5.0 (`41d10b59730`) under `deps/zephyr` and hal_stm32 `c9550199186236d610092f4005f8c9bae2a6bfcf` under `deps/modules/hal/stm32`. Perform the normal west dependency checkout before applying. Extract the package into `applications/iot-edge`.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\patches\apply_patches.ps1 -CheckOnly
# Continue only after successful preflight on both repositories.
if ($LASTEXITCODE -eq 0) {
    powershell -NoProfile -ExecutionPolicy Bypass -File .\patches\apply_patches.ps1
}
```

Python alternatives use `check` and `apply` with the same root argument. Both verify patch SHA-256 values, replay into temporary indexes and check target blobs before any branch change. A verified archive also checks full tree IDs. Matching trees are skipped. A clean base gets local branches `telit-usb-host-patched` and `telit-hal-patched` with changes staged. Inspect both repositories. No automatic fetch, reset, commit, flash or rollback. On interruption inspect both indexes before proceeding. An installed tree may report a different Git build string from the original four-commit history.

## Order and ownership

| No. | Repository | Change |
|---|---|---|
| 01 | Zephyr | STM32 UHC, clock/IRQ integration, H5 DTS, board and bindings |
| 02 | Zephyr | Vendor Serial registration, Telit matching and initial UART implementation |
| 03 | Zephyr | USB string descriptor request helper and prototype |
| 04 | Zephyr | CDC notification and speed-change structures |
| 05 | Zephyr | CDC-ECM source, Kconfig and CMake |
| 06 | Zephyr | Telit IAD, multicast fallback, Ethernet API and RX capacity |
| 07 | Zephyr | Initial completion reference cleanup, retained as input for 11 |
| 08 | HAL | DRD multi-packet OUT PID synchronization |
| 09 | Zephyr | Vendor Serial readiness, owned buffers, cancellation and callback identity |
| 10 | Zephyr | Async UART backend open/close ordering, buffer ownership and TX error cleanup |
| 11 | Zephyr | ECM generation, slot ownership, I/O locking and ZLP lifecycle |
| 12 | HAL | Unmapped channel guards in both directions and single-buffer IN bounds |
| 13 | Zephyr | Offline gate, cancellation order and delayed next IN request after error |
| 14 | Zephyr | Release copied packet on disconnect race and handle refused resubmission |

Local chain after the Zephyr base is `fc5c4f7767c`, `978a90ef13a`, `11a85577446`, `7575a57773b`. The last three correspond to the recorded imports `52aea71cff6`, `54b5d04427d`, `764cd564af0`. Intermediate files include local edits. Apply each repository's complete ordered set before building. No changes to LL USB, the DNS resolver, USB host core or the shell core were identified.

## Verification boundary

Release checks and remaining limits are recorded in [HANDOFF.md](HANDOFF.md). Keep a matching ELF with each board log.
