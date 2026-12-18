# Append previously unused entries to selected Goods FMGs in a separate local binder.
param([Parameter(Mandatory)][string]$RequestPath,[Parameter(Mandatory)][string]$ReportPath)
$ErrorActionPreference = 'Stop'
if (-not ('SoulsFormats.FMG' -as [type])) {
    [void][Runtime.InteropServices.NativeLibrary]::Load((Join-Path $env:ABYSS_GAME 'oo2core_9_win64.dll'))
    Add-Type -Path $env:ABYSS_SOULSFORMATS
}
$request = Get-Content -Raw -LiteralPath $RequestPath -Encoding utf8 | ConvertFrom-Json
if (Test-Path -LiteralPath $request.outputFile) { throw 'Choose a new output file' }
$binder = [SoulsFormats.BND4]::Read([string]$request.targetFile)
$count = 0
foreach ($task in $request.tasks) {
    $spec = $task.spec
    $member = @($binder.Files | Where-Object { $_.ID -eq $spec.memberId -and $_.Name -ceq $spec.memberName })
    if ($member.Count -ne 1 -or [IO.Path]::GetFileName($member[0].Name) -notmatch '^Goods(Name|Info|Caption)(?:_dlc\d+)?\.fmg$') {
        throw 'Expected exactly one matching Goods text file'
    }
    $fmg = [SoulsFormats.FMG]::Read($member[0].Bytes)
    foreach ($row in $spec.rows) {
        if ($row.beforeExists -or $row.occurrence -ne 0 -or @($fmg.Entries | Where-Object ID -eq $row.id).Count) {
            throw "FMG entry conflict for $($row.id)"
        }
        $fmg.Entries.Add([SoulsFormats.FMG+Entry]::new([int]$row.id, [string]$row.after))
        $count++
    }
    $member[0].Bytes = $fmg.Write()
}
$binder.Write([string]$request.outputFile)
$after = [SoulsFormats.BND4]::Read([string]$request.outputFile)
foreach ($task in $request.tasks) {
    $spec = $task.spec
    $member = @($after.Files | Where-Object { $_.ID -eq $spec.memberId -and $_.Name -ceq $spec.memberName })
    if ($member.Count -ne 1) { throw 'Missing output member' }
    $fmg = [SoulsFormats.FMG]::Read($member[0].Bytes)
    foreach ($row in $spec.rows) {
        $entry = @($fmg.Entries | Where-Object ID -eq $row.id)
        if ($entry.Count -ne 1 -or $entry[0].Text -cne $row.after) { throw 'FMG readback failed' }
    }
}
@{status='APPLIED'; applied=$count; writes=1} | ConvertTo-Json | Set-Content -LiteralPath $ReportPath -Encoding utf8
