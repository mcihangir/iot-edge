[CmdletBinding()]
param([string]$Root = '', [switch]$CheckOnly)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'patch_helpers.ps1')
$mode = if ($CheckOnly) { 'check' } else { 'apply' }
Invoke-EdgeDependencyTool $Root $mode
