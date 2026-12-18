#requires -Version 7.4
# Each edit inserts a MAIN wait for flag 7510 at the given zero-based index (the beta3 alive wait). Bindings only shift.
[CmdletBinding()]
param([string] $Name)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$tools = (Resolve-Path (Join-Path $PSScriptRoot '../../../tools')).Path
$sf = "$tools\EldenNR-FiveHero-ComponentKit\EmevdThreeWay\bin\Release\net8.0"
$env:Path = "$sf;$env:Path"
Add-Type -Path "$sf\SoulsFormats.dll"
$schema = Get-Content "$tools\DarkScript3\DarkScript3\Resources\nr-common.emedf.json" -Raw -Encoding utf8 |
    ConvertFrom-Json -AsHashtable
$ops = @{}
foreach ($bank in $schema.main_classes) {
    foreach ($op in $bank.instrs) { $ops["$($bank.index)[$($op.index)]"] = $op }
}
$cmp = ($schema.enums | Where-Object name -eq 'Comparison Type').values
if ($cmp['2'] -ne 'Greater' -or $cmp['0'] -ne 'Equal') { throw 'Unexpected NR comparison enum' }
$zero = '00000000000000000000000000000000000000000000803F'
$alive = '00000000000000000200000000000000000000000000803F'
# 3[0] IF Event Flag(MAIN, ON, type 0, 7510)
$gate = '00010000561D0000'

function Get-Digest([byte[]]$Bytes) {
    [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($Bytes)).ToLowerInvariant()
}
function Get-EventBytes($File, $Entry) {
    # A single-event EVD gives the same table offsets regardless of preceding events.
    $one = [SoulsFormats.EMEVD]::new($File.Format)
    $one.Events.Add($Entry)
    return ,$one.Write()
}
function Test-HpLine($Entry, [int]$At, [string]$Hex) {
    $line = $Entry.Instructions[$At]
    $bindings = @($Entry.Parameters | Where-Object InstructionIndex -eq $At)
    if ($line.Bank -ne 4 -or $line.ID -ne 2 -or $null -ne $line.Layer -or
        [Convert]::ToHexString($line.ArgData) -ne $Hex -or $bindings.Count -ne 1 -or
        $bindings[0].TargetStartByte -ne 4 -or $bindings[0].SourceStartByte -ne 0 -or
        $bindings[0].ByteCount -ne 4 -or $bindings[0].UnkID -ne 0) {
        throw "Unexpected HP check or X0 binding in $($Entry.ID) line $At"
    }
    $Entry.Parameters.IndexOf($bindings[0])
}
function Add-ArenaWait($Entry, [int]$At) {
    # MAIN wait for 7510 (someone entered the nightlord arena) right before the beta3 alive wait.
    [void](Test-HpLine $Entry $At $alive)
    [void](Test-HpLine $Entry ($At + 1) $zero)
    for ($k = 0; $k -lt $At; $k++) {
        $i = $Entry.Instructions[$k]
        if (!(($i.Bank -eq 1003 -and $i.ID -eq 2) -or ($i.Bank -eq 3 -and $i.ID -eq 0))) {
            throw "Line $k of $($Entry.ID) is $($i.Bank)[$($i.ID)]: only END IF / IF flag lines may precede the gate"
        }
    }
    foreach ($p in $Entry.Parameters) {
        if ($p.InstructionIndex -ge $At) { $p.InstructionIndex++ }
    }
    $Entry.Instructions.Insert($At, [SoulsFormats.EMEVD+Instruction]::new(3, 0, [Convert]::FromHexString($gate)))
}
function Remove-VerifiedWait($Entry, [int]$At) {
    # Called on readback only. The gate must be unbound and followed by the untouched alive and zero waits.
    $line = $Entry.Instructions[$At]
    if ($line.Bank -ne 3 -or $line.ID -ne 0 -or [Convert]::ToHexString($line.ArgData) -ne $gate -or
        @($Entry.Parameters | Where-Object InstructionIndex -eq $At).Count) { throw "Gate missing in $($Entry.ID)" }
    [void](Test-HpLine $Entry ($At + 1) $alive)
    [void](Test-HpLine $Entry ($At + 2) $zero)
    $Entry.Instructions.RemoveAt($At)
    foreach ($p in $Entry.Parameters) {
        if ($p.InstructionIndex -gt $At) { $p.InstructionIndex-- }
    }
}
function Format-TargetEvent($Entry) {
    "Event $($Entry.ID) Rest=$($Entry.RestBehavior) Instructions=$($Entry.Instructions.Count) Params=$($Entry.Parameters.Count)"
    foreach ($p in $Entry.Parameters) {
        '  Param line={0:D4} byte={1} <- X{2}_{3} unk={4}' -f $p.InstructionIndex,$p.TargetStartByte,$p.SourceStartByte,$p.ByteCount,$p.UnkID
    }
    for ($k = 0; $k -lt $Entry.Instructions.Count; $k++) {
        $i = $Entry.Instructions[$k]
        $key = "$($i.Bank)[$($i.ID)]"
        $op = $ops[$key]
        $b = $i.ArgData
        $off = 0
        $fields = foreach ($a in $op.args) {
            $size = @(1,2,4,1,2,4,4)[$a.type]
            $off += ($size - $off % $size) % $size
            $v = switch ($a.type) {
                0 { $b[$off] }
                1 { [BitConverter]::ToUInt16($b,$off) }
                2 { [BitConverter]::ToUInt32($b,$off) }
                3 { [int]$b[$off] - 256 * [int]($b[$off] -ge 128) }
                4 { [BitConverter]::ToInt16($b,$off) }
                5 { [BitConverter]::ToInt32($b,$off) }
                6 { [BitConverter]::ToSingle($b,$off).ToString('R',[cultureinfo]::InvariantCulture) }
                default { throw "Unhandled field in $key" }
            }
            if ($a.enum_name -eq 'Comparison Type') { $v = "$v/$($cmp[[string]$v])" }
            foreach ($p in $Entry.Parameters) {
                if ($p.InstructionIndex -eq $k -and $p.TargetStartByte -eq $off) {
                    $v = "X$($p.SourceStartByte)_$($p.ByteCount)"
                }
            }
            "$($a.name)=$v"
            $off += $size
        }
        if (($off + 3 -band -4) -ne $b.Length -or $null -ne $i.Layer) { throw "Layout mismatch in $key" }
        '  {0:D4} {1} {2}({3})  hex={4}' -f $k,$key,$op.name,($fields -join ', '),[Convert]::ToHexString($b)
    }
    ''
}

$jobs = @(Get-ChildItem -LiteralPath "$PSScriptRoot\edits" -Filter '*.txt' -File |
    Where-Object { !$Name -or $_.BaseName -eq $Name } | Sort-Object Name)
if (!$jobs.Count) { throw "No edit for $Name" }
foreach ($dir in 'after\event','delta','decoded') {
    [void][IO.Directory]::CreateDirectory("$PSScriptRoot\$dir")
}
foreach ($job in $jobs) {
    $stem = $job.BaseName
    $file = "$stem.emevd.dcx"
    $src = "$PSScriptRoot\before\event\$file"
    $dst = "$PSScriptRoot\after\event\$file"
    $edits = @{}
    $beforeHash = (Get-FileHash -LiteralPath $src -Algorithm SHA256).Hash.ToLowerInvariant()
    $lines = Get-Content -LiteralPath $job.FullName
    if ($lines[0] -cne "source $beforeHash") { throw "Input hash mismatch for $file" }
    foreach ($line in $lines | Select-Object -Skip 1) {
        if ($line -notmatch '^wait-arena (\d+) (\d+)$') { throw "Invalid command $line" }
        $edits.Add([long]$Matches[1],[int]$Matches[2])
    }
    $source = [SoulsFormats.EMEVD]::Read($src)
    $original = [SoulsFormats.DCX]::Decompress($src)
    $before = [SoulsFormats.EMEVD]::Read($original)
    foreach ($id in $edits.Keys) {
        $hits = @($source.Events | Where-Object ID -eq $id)
        if ($hits.Count -ne 1) { throw "Missing or ambiguous event $id" }
        Add-ArenaWait $hits[0] $edits[$id]
    }
    if (!$edits.Count) { throw "No edits for $file" }
    $source.Write($dst)
    $afterHash = (Get-FileHash -LiteralPath $dst -Algorithm SHA256).Hash.ToLowerInvariant()
    $written = [SoulsFormats.DCX]::Decompress($dst)
    $after = [SoulsFormats.EMEVD]::Read($written)
    if ($before.Events.Count -ne $after.Events.Count -or
        ![Linq.Enumerable]::SequenceEqual[byte]($written, $after.Write())) { throw "Readback layout mismatch for $file" }

    $text = [Collections.Generic.List[string]]::new()
    $text.Add("$file  SHA256=$afterHash")
    $text.Add('')
    $diff = for ($j = 0; $j -lt $before.Events.Count; $j++) {
        $a = $before.Events[$j]
        $b = $after.Events[$j]
        if ($a.ID -ne $b.ID) { throw "Event order changed in $file at $j" }
        $oldBytes = Get-EventBytes $before $a
        $newBytes = Get-EventBytes $after $b
        $count = $b.Instructions.Count
        $paramsAfter = $b.Parameters.Count
        $action = 'IDENTICAL'
        if ($edits.ContainsKey($a.ID)) {
            $at = $edits[$a.ID]
            $text.AddRange([string[]](Format-TargetEvent $b))
            Remove-VerifiedWait $b $at
            if ($count -ne $a.Instructions.Count + 1 -or $paramsAfter -ne $a.Parameters.Count) {
                throw "Unexpected delta for $($a.ID)"
            }
            $restored = Get-EventBytes $after $b
            $action = "INSERT 3[0] 7510 @$at"
        } else {
            $restored = $newBytes
        }
        if (![Linq.Enumerable]::SequenceEqual[byte]($oldBytes, $restored)) { throw "Unexpected change in $file event $($a.ID)" }
        [pscustomobject]@{
            index=$j; eventId=$a.ID; result=$action; rest=$a.RestBehavior
            instructionsBefore=$a.Instructions.Count; instructionsAfter=$count
            paramsBefore=$a.Parameters.Count; paramsAfter=$paramsAfter
            eventBeforeSha256=Get-Digest $oldBytes; eventAfterSha256=Get-Digest $newBytes
            exactAfterUndo=$true
        }
    }
    if (![Linq.Enumerable]::SequenceEqual[byte]($original, $after.Write())) { throw "Full EVD did not restore for $file" }
    $diff | Export-Csv -LiteralPath "$PSScriptRoot\delta\$stem.csv" -NoTypeInformation -Encoding utf8
    $text | Set-Content -LiteralPath "$PSScriptRoot\decoded\$stem.txt" -Encoding utf8
    @("$beforeHash  before/event/$file", "$afterHash  after/event/$file") |
        Set-Content -LiteralPath "$PSScriptRoot\delta\$stem.sha256" -Encoding ascii
    "$file : $($diff.Count) events, $($edits.Count) inserted, $($diff.Count - $edits.Count) identical, full EVD restored byte-for-byte"
}
