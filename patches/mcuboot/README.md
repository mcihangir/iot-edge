# Workspace dependency for MCUboot

**20 December 2026 · Zephyr v4.5.0 · West 1.5.0**

The [manifest patch](01_tf_psa_crypto.patch) adds only `tf-psa-crypto` to the external workspace allowlist. Zephyr supplies the revision. The patch includes the surrounding project list so its intended workspace is visible during review. It targets `manifest/west.yml`, outside the application repository. Keep that edit when moving or cloning the workspace.

## Current board workspace

No installation is required on the tested machine. From applications/iot-edge in the activated PowerShell environment, inspect the dependency if needed.

```powershell
west list tf-psa-crypto
git -C ../../deps/modules/crypto/tf-psa-crypto rev-parse HEAD
git -C ../../deps/modules/crypto/tf-psa-crypto rev-parse --verify refs/heads/manifest-rev
python patches/dependency_patches.py verify ../..
```

The expected crypto revision for all three revision checks is `765af96a20a2b408474dcd950372ba9af4d26b62`. The final command independently checks the original 14 USB/HAL patches and 12 listed source files. No changes to that manifest or its checksums are needed.

## New workspace only

With the original allowlist, apply the patch from applications/iot-edge before the initial dependency sync. Skip it if the name is present. If the context differs, review the manifest manually. Preserve any additional projects.

```powershell
$patch = (Resolve-Path .\patches\mcuboot\01_tf_psa_crypto.patch).Path
git -C ../../manifest apply --check "$patch"
if ($LASTEXITCODE -ne 0) { throw "Review the import allowlist before applying" }
git -C ../../manifest apply "$patch"
if ($LASTEXITCODE -ne 0) { throw "Manifest patch failed" }
git -C ../../manifest diff -- west.yml
```

Run `west update` only on a fresh workspace before applying local USB and HAL changes. Then follow the [USB/HAL restore guide](../README.md) and the [Sysbuild guide](../../docs/21_mcuboot_sysbuild.md). A general update on the working board workspace can move dependency checkouts away from local revisions.

## Symptoms observed during integration

| Symptom | Explanation and recovery |
|---|---|
| Mbed TLS reports a missing tfpsacrypto target | Inspect the allowlist, West project path and checkout. The required path is deps/modules/crypto/tf-psa-crypto. |
| West refuses a targeted update | West 1.5.0 rejected this imported project. Use the clean workspace route above for reproducibility. |
| zephyr_module.py fails on manifest-rev | A manual clone lacked West metadata. In the original recovery, HEAD was verified against the pinned SHA and the missing manifest-rev ref was created there. West owns this ref. Avoid modifying existing refs. |
| CMake source mismatch after enabling Sysbuild | Run one pristine build in build/primary. No patch to CMake or Zephyr is needed. |
