[CmdletBinding()]
param([string]$Root = 'C:\Data\Projects\zephyr\zephyrproject')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'patch_helpers.ps1')
Invoke-EdgeDependencyTool $Root 'export'
