function Invoke-EdgeDependencyTool([string]$Root, [string]$Mode) {
    if (!$Root) {
        $candidate = Get-Item -LiteralPath $PSScriptRoot
        while ($candidate -and !(Test-Path -LiteralPath (Join-Path $candidate.FullName 'deps\zephyr\.git'))) {
            $candidate = $candidate.Parent
        }
        if (!$candidate) { throw 'Supply -Root <zephyrproject path>.' }
        $Root = $candidate.FullName
    }
    $resolved = (Resolve-Path -LiteralPath $Root).Path
    & python (Join-Path $PSScriptRoot 'dependency_patches.py') $Mode $resolved
    if ($LASTEXITCODE -ne 0) { throw "Dependency $Mode failed. Inspect the output above." }
}
