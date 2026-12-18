# sfx-models.ps1 -List "<flver>;<flver>..." -Out <json>: vertex count and material names of each FLVER, so fxr.py
# can tell a same-numbered NR effect model from the source's (melee-b ERR s88240 is the thrown Smithscript
# hammer, NR s88240 another model).
param([Parameter(Mandatory = $true)][string]$List, [Parameter(Mandatory = $true)][string]$Out)
$ErrorActionPreference = 'Stop'
$P = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
[Reflection.Assembly]::LoadFrom("$P/tools/FlverMergeTool/bin/Release/net8.0/SoulsFormats.dll") | Out-Null
$result = [ordered]@{}
foreach ($path in $List -split ';') {
    $f = [SoulsFormats.FLVER2]::Read($path)
    $result[$path] = [ordered]@{
        vertices  = ($f.Meshes | ForEach-Object { $_.Vertices.Count } | Measure-Object -Sum).Sum
        materials = @($f.Materials | ForEach-Object { [IO.Path]::GetFileName($_.MTD) })
    }
}
$result | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $Out -Encoding utf8
