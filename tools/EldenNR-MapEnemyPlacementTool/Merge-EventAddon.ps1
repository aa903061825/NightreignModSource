param([string]$placedPath,[string]$addonPath,[string]$output,[string]$report)
$ErrorActionPreference='Stop'
Add-Type -Path (Join-Path $PSScriptRoot 'bin/Release/net10.0/Andre.SoulsFormats.dll')
[Environment]::CurrentDirectory=Join-Path $PSScriptRoot 'bin/Release/net10.0'
if(Test-Path -LiteralPath $output){throw 'Output already exists.'}
$source=[SoulsFormats.EMEVD]::Read($placedPath)
$addon=[SoulsFormats.EMEVD]::Read($addonPath)
if($addon.StringData.Length -ne 0 -or $addon.LinkedFileOffsets.Count -ne 0){throw 'Addon must have no external strings or linked files.'}
if(@($addon.Events | Group-Object ID | Where-Object Count -gt 1).Count){throw 'Duplicate addon event IDs.'}
$sourceSnapshot=[SoulsFormats.EMEVD]::Read($placedPath)
$sourceRoot=@($source.Events | Where-Object {$_.ID -eq 0})[0]
$addonRoot=@($addon.Events | Where-Object {$_.ID -eq 0})[0]
if($null -eq $addonRoot -or $addonRoot.Parameters.Count -ne 0){throw 'Addon needs a parameter-free event 0.'}
$oldCount=$sourceRoot.Instructions.Count
foreach ($evt in $addon.Events) {
    if ($evt.ID -eq 0) { continue }
    if (@($source.Events | Where-Object {$_.ID -eq $evt.ID}).Count -gt 0) { throw 'Actor event ID collision.' }
    $source.Events.Add($evt)
}
foreach ($ins in $addonRoot.Instructions) { $sourceRoot.Instructions.Add($ins) }
New-Item -ItemType Directory -Path (Split-Path -Parent $output) -Force | Out-Null
$source.Write($output)
$readback=[SoulsFormats.EMEVD]::Read($output)
$finalRoot=@($readback.Events | Where-Object {$_.ID -eq 0})[0]
if ($finalRoot.Instructions.Count -ne $oldCount+$addonRoot.Instructions.Count) { throw 'Constructor count mismatch.' }
foreach ($evt in $sourceSnapshot.Events) {
    $actual=@($readback.Events | Where-Object {$_.ID -eq $evt.ID})[0]
    if ($evt.ID -eq 0) {
        for ($i=0;$i -lt $oldCount;$i++) {
            $a=$evt.Instructions[$i];$b=$actual.Instructions[$i]
            if ($a.Bank -ne $b.Bank -or $a.ID -ne $b.ID -or [Convert]::ToHexString($a.ArgData) -ne [Convert]::ToHexString($b.ArgData)) { throw 'Existing constructor instruction changed.' }
        }
    } elseif (($evt | ConvertTo-Json -Depth 80 -Compress) -ne ($actual | ConvertTo-Json -Depth 80 -Compress)) { throw "Existing event $($evt.ID) changed." }
}
if ([Convert]::ToHexString($sourceSnapshot.StringData) -ne [Convert]::ToHexString($readback.StringData)) { throw 'Source strings changed.' }
if (($sourceSnapshot.LinkedFileOffsets -join ',') -ne ($readback.LinkedFileOffsets -join ',')) { throw 'Source links changed.' }
if ($readback.Events.Count -ne $sourceSnapshot.Events.Count+$addon.Events.Count-1) { throw 'Unexpected added event count.' }
@{status='PASS';existingEventsPreserved=$sourceSnapshot.Events.Count;addedEvents=@($addon.Events | Where-Object ID -ne 0 | ForEach-Object ID)} | ConvertTo-Json | Set-Content -LiteralPath $report -Encoding utf8
Write-Output 'PASS: EMEVD event addition and original events preserved.'
