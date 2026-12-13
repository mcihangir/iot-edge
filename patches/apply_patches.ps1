[CmdletBinding()]
param([string]$Root = '', [switch]$CheckOnly)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'patch_helpers.ps1')
if (!$Root) {
    $candidate = Get-Item -LiteralPath $PSScriptRoot
    while ($candidate -and !(Test-Path -LiteralPath (Join-Path $candidate.FullName 'deps\zephyr\.git'))) { $candidate = $candidate.Parent }
    if (!$candidate) { throw 'Workspace not found. Supply -Root <zephyrproject path>.' }
    $Root = $candidate.FullName
}
$Root = (Resolve-Path -LiteralPath $Root).Path
$manifestPath = Join-Path $PSScriptRoot 'manifest.json'
if (!(Test-Path -LiteralPath $manifestPath)) { throw 'Incomplete exporter package. Run export_patches.ps1 first on the original workspace.' }
$m = Get-Content -Raw -LiteralPath $manifestPath | ConvertFrom-Json
$expectedNames = @('01_stm32_usb_host.patch','02_usb_vendor_serial.patch','03_usb_string_descriptor.patch','04_usb_cdc_notifications.patch','05_usb_cdc_ecm.patch','06_telit_ecm_compatibility.patch','07_usb_ecm_lifecycle_fix.patch','08_stm32_hal_data_pid_fix.patch')
if ($m.schema -ne 1 -or $m.patches.Count -ne 8) { throw 'Invalid patch manifest.' }
for ($i=0; $i -lt 8; $i++) {
    $entry = $m.patches[$i]
    $repo = if ($i -eq 7) {'hal_stm32'} else {'zephyr'}
    if ($entry.file -cne $expectedNames[$i] -or $entry.repository -cne $repo) { throw 'Unexpected patch order or repository.' }
    $file = Join-Path $PSScriptRoot $entry.file
    if (!(Test-Path -LiteralPath $file) -or (Get-FileHash -Algorithm SHA256 -LiteralPath $file).Hash -ne $entry.sha256) { throw "Patch missing or modified: $file" }
}
$repos = @(
    @{Repo=(Join-Path $Root 'deps\zephyr'); Base=$m.zephyr_base; Target=$m.zephyr_target_tree; Branch='telit-usb-host-patched'; Files=@($expectedNames[0..6] | ForEach-Object { Join-Path $PSScriptRoot $_ }); Skip=$false},
    @{Repo=(Join-Path $Root 'deps\modules\hal\stm32'); Base=$m.hal_base; Target=$m.hal_target_tree; Branch='telit-hal-patched'; Files=@(Join-Path $PSScriptRoot $expectedNames[7]); Skip=$false}
)
# Preflight BOTH repositories before modifying either one.
foreach ($r in $repos) {
    $head = Invoke-Git $r.Repo @('rev-parse','HEAD')
    $tree = Get-WorkingTree $r.Repo
    if ($tree -eq $r.Target) {
        $indexTree = Invoke-Git $r.Repo @('write-tree')
        $baseTree = Invoke-Git $r.Repo @('rev-parse','HEAD^{tree}')
        if ($indexTree -ne $tree -and $indexTree -ne $baseTree) { throw "Unexpected staged changes: $($r.Repo)" }
        $r.Skip=$true
        Write-Host "Already matches the target: $($r.Repo)"
        continue
    }
    if ($head -ne $r.Base) { throw "Wrong base revision: $($r.Repo). Expected $($r.Base); actual $head" }
    if (@(Invoke-Git $r.Repo @('status','--porcelain')).Count -ne 0) { throw "Local changes found: $($r.Repo). Nothing overwritten." }
    $existing = @(Invoke-Git $r.Repo @('branch','--list',$r.Branch))
    $current = Invoke-Git $r.Repo @('branch','--show-current')
    if ($existing.Count -gt 0 -and $current -ne $r.Branch) { throw "Branch $($r.Branch) already exists. Inspect it first." }
    $tested = Test-PatchSeries $r.Repo $r.Base $r.Files
    if ($tested -ne $r.Target) { throw "Patch preflight tree mismatch: $($r.Repo)" }
    Write-Host "Preflight passed: $($r.Repo)"
}
if ($CheckOnly) { Write-Host 'Check-only complete; no working-tree or branch changes.'; return }
foreach ($r in $repos) {
    if ($r.Skip) { continue }
    $current = Invoke-Git $r.Repo @('branch','--show-current')
    if ($current -ne $r.Branch) { Invoke-Git $r.Repo @('switch','-c',$r.Branch) }
    foreach ($file in $r.Files) {
        Write-Host "Applying $(Split-Path -Leaf $file)"
        Invoke-Git $r.Repo @('apply','--index','--whitespace=nowarn',$file)
    }
    if ((Invoke-Git $r.Repo @('write-tree')) -ne $r.Target -or (Get-WorkingTree $r.Repo) -ne $r.Target) { throw "Final tree mismatch: $($r.Repo)" }
    Invoke-Git $r.Repo @('status','--short')
}
Write-Host 'Dependency patch installation complete. Changes are staged; no automatic commit, fetch, reset, build or flash.' -ForegroundColor Green
