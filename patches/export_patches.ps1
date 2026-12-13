[CmdletBinding()]
param([string]$Root = 'C:\Data\Projects\zephyr\zephyrproject')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'patch_helpers.ps1')
$Root = (Resolve-Path -LiteralPath $Root).Path
$z = Join-Path $Root 'deps\zephyr'
$h = Join-Path $Root 'deps\modules\hal\stm32'
$zb = Invoke-Git $z @('rev-parse','41d10b59730^{commit}')
$z1 = Invoke-Git $z @('rev-parse','fc5c4f7767c^{commit}')
$z2 = Invoke-Git $z @('rev-parse','978a90ef13a^{commit}')
$z3 = Invoke-Git $z @('rev-parse','11a85577446^{commit}')
$z4 = Invoke-Git $z @('rev-parse','7575a57773ba758dbd2cff6c3d5f1a3e3655fb37^{commit}')
$hb = 'c9550199186236d610092f4005f8c9bae2a6bfcf'
if ((Invoke-Git $z @('rev-parse','HEAD')) -ne $z4 -or (Invoke-Git $h @('rev-parse','HEAD')) -ne $hb) { throw 'The dependency HEADs differ from the reviewed snapshot. Export stopped.' }
$chain = @($zb,$z1,$z2,$z3,$z4)
for ($i=1; $i -lt $chain.Count; $i++) {
    if ((Invoke-Git $z @('rev-parse',($chain[$i]+'^'))) -ne $chain[$i-1]) { throw 'Unexpected commit ancestry.' }
}
# The final reviewed source snapshot is the authority, including its known cosmetic whitespace.
$expected = @(
    @{Repo=$z; Path='subsys/usb/host/class/usbh_cdc_ecm.c'; Hash='c82cb7038a7'},
    @{Repo=$z; Path='subsys/usb/host/class/usbh_vendor_serial.c'; Hash='65c1cdce820'},
    @{Repo=$h; Path='stm32cube/stm32h5xx/drivers/src/stm32h5xx_hal_hcd.c'; Hash='61cb1462'}
)
foreach ($f in $expected) {
    $hash = Invoke-Git $f.Repo @('hash-object',('--path='+$f.Path),$f.Path)
    if (!$hash.StartsWith($f.Hash)) { throw "Source differs from the reviewed snapshot: $($f.Path)" }
}
$names = @('01_stm32_usb_host.patch','02_usb_vendor_serial.patch','03_usb_string_descriptor.patch','04_usb_cdc_notifications.patch','05_usb_cdc_ecm.patch','06_telit_ecm_compatibility.patch','07_usb_ecm_lifecycle_fix.patch','08_stm32_hal_data_pid_fix.patch')
$work = Join-Path ([System.IO.Path]::GetTempPath()) ('telit-patches-'+[guid]::NewGuid().ToString('N'))
$stage = Join-Path $work 'patches'
New-Item -ItemType Directory -Path $stage -Force | Out-Null
try {
    foreach ($i in @(0,1,5,6,7)) { Copy-Item -LiteralPath (Join-Path $PSScriptRoot $names[$i]) -Destination $stage }
    # Export complete patches from the actual local cherry-pick objects. No network fetch.
    for ($i=2; $i -le 4; $i++) {
        $out = Join-Path $stage $names[$i]
        Invoke-Git $z @('diff','--binary','--full-index','--no-ext-diff','--no-textconv',('--output='+$out),$chain[$i-1],$chain[$i],'--')
        if (!(Test-Path -LiteralPath $out) -or (Get-Item -LiteralPath $out).Length -eq 0) { throw "Missing/empty patch: $out" }
    }
    $zp = @($names[0..6] | ForEach-Object { Join-Path $stage $_ })
    $hp = @(Join-Path $stage $names[7])
    $zt = Get-WorkingTree $z
    $ht = Get-WorkingTree $h
    $actualZ = Test-PatchSeries $z $zb $zp
    $actualH = Test-PatchSeries $h $hb $hp
    if ($actualZ -ne $zt -or $actualH -ne $ht) { throw 'Patch result does not exactly match the current dependency trees. No archive created.' }
    $manifest = [ordered]@{schema=1; zephyr_base=$zb; zephyr_target_tree=$zt; hal_base=$hb; hal_target_tree=$ht; local_import_commits=@($z1,$z2,$z3,$z4); patches=@()}
    for ($i=0; $i -lt $names.Count; $i++) {
        $repo = if ($i -eq 7) {'hal_stm32'} else {'zephyr'}
        $manifest.patches += [ordered]@{file=$names[$i]; repository=$repo; sha256=(Get-FileHash -Algorithm SHA256 -LiteralPath (Join-Path $stage $names[$i])).Hash.ToLowerInvariant()}
    }
    $manifest | ConvertTo-Json -Depth 6 | Set-Content -Encoding UTF8 -LiteralPath (Join-Path $stage 'manifest.json')
    foreach ($f in @('apply_patches.ps1','patch_helpers.ps1','README.md','HANDOFF.md')) { Copy-Item -LiteralPath (Join-Path $PSScriptRoot $f) -Destination $stage }
    $downloads = Join-Path $env:USERPROFILE 'Downloads'
    $zip = Join-Path $downloads 'patches.zip'
    if (Test-Path -LiteralPath $zip) { $zip = Join-Path $downloads ('patches-'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff')+'.zip') }
    Compress-Archive -LiteralPath $stage -DestinationPath $zip
    Write-Host 'All 8 patches applied to temporary indexes and matched both reviewed dependency trees.' -ForegroundColor Green
    Write-Host "Complete archive: $zip"
} finally {
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
}
