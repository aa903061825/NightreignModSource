[CmdletBinding()]
param([switch]$Open, [switch]$ForceSource, [string]$PythonExecutable)
$ErrorActionPreference='Stop'
& (Join-Path $PSScriptRoot 'Extract-Source.ps1') -Force:$ForceSource
& (Join-Path $PSScriptRoot 'Refresh-NativeText.ps1') -Force:$ForceSource
foreach($role in @('err','native','current')) {
    & (Join-Path $PSScriptRoot 'Extract-Comparison.ps1') -Role $role -Force:$ForceSource
}
if ($PythonExecutable) {
    & $PythonExecutable -X utf8 (Join-Path $PSScriptRoot 'catalog.py') --build
} else {
    & py -3 -X utf8 (Join-Path $PSScriptRoot 'catalog.py') --build
}
if ($LASTEXITCODE -ne 0) { throw 'Catalog reconciliation failed; inspect the reported source or manifest mismatch.' }
if ($Open) { Start-Process -FilePath ([IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../Catalogs/ERR/index.html'))) }
