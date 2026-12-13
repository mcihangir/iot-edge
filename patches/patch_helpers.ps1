# Shared helpers. Compatible with Windows PowerShell 5.1 / PowerShell 7.
$ErrorActionPreference = 'Stop'
function Invoke-Git([string]$Repo, [string[]]$Arguments) {
    & git -C $Repo @Arguments
    if ($LASTEXITCODE -ne 0) { throw "Git failed ($LASTEXITCODE): $Repo : $($Arguments -join ' ')" }
}
function With-TemporaryIndex([scriptblock]$Action) {
    $oldIndex = $env:GIT_INDEX_FILE
    $index = Join-Path ([System.IO.Path]::GetTempPath()) ("telit-index-" + [guid]::NewGuid().ToString('N'))
    try {
        $env:GIT_INDEX_FILE = $index
        & $Action
    } finally {
        if ($null -eq $oldIndex) { Remove-Item Env:GIT_INDEX_FILE -ErrorAction SilentlyContinue }
        else { $env:GIT_INDEX_FILE = $oldIndex }
        Remove-Item -LiteralPath $index,"$index.lock" -Force -ErrorAction SilentlyContinue
    }
}
function Assert-NoUntracked([string]$Repo) {
    $untracked = @(Invoke-Git $Repo @('ls-files','--others','--exclude-standard'))
    if ($untracked.Count -ne 0) { throw "Untracked files in $Repo. Preserve or move them before proceeding." }
}
function Get-WorkingTree([string]$Repo) {
    Assert-NoUntracked $Repo
    $indexTree = Invoke-Git $Repo @('write-tree')
    With-TemporaryIndex {
        Invoke-Git $Repo @('read-tree',$indexTree)
        Invoke-Git $Repo @('add','-u','--')
        Invoke-Git $Repo @('write-tree')
    }
}
function Test-PatchSeries([string]$Repo, [string]$Base, [string[]]$PatchFiles) {
    With-TemporaryIndex {
        Invoke-Git $Repo @('read-tree',$Base)
        foreach ($file in $PatchFiles) {
            Invoke-Git $Repo @('apply','--cached','--check','--whitespace=nowarn',$file)
            Invoke-Git $Repo @('apply','--cached','--whitespace=nowarn',$file)
        }
        Invoke-Git $Repo @('write-tree')
    }
}
