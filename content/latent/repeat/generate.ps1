param([Parameter(Mandatory)][string]$Source, [Parameter(Mandatory)][string]$WorkRoot)
# Repeat-tier retirement 1900998900: 490 instances each waiting on "player has tier N+1" every frame
# become one instance that scans the five families in turn (one family per 3 frames, 16-frame cycle).
# Rule kept: player has tier N+1 -> remove goods N (99) and clear SpEffect N. Added guard: only when SpEffect N is on,
# so the removal is not repeated every cycle while N+1 is held.
$ErrorActionPreference = 'Stop'
$tools = [IO.Path]::GetFullPath("$PSScriptRoot/../../../tools")
$W = [IO.Path]::GetFullPath($WorkRoot)
$Source = [IO.Path]::GetFullPath($Source)
$rel = 'event/common.emevd.dcx'
$lib = "$tools/InspectParamRows/bin/Release/net8.0/SoulsFormats.dll"
$oodle = "$tools/deps/oo2core_9_win64.dll"
if (Test-Path "$W/delta/$rel") { throw "Output file already exists" }
[void][Runtime.InteropServices.NativeLibrary]::Load($oodle); Add-Type -Path $lib
[Environment]::CurrentDirectory = (Split-Path $oodle -Parent)
function Save($p, $x) { [IO.Directory]::CreateDirectory((Split-Path $p)) | Out-Null; [IO.File]::WriteAllText($p, ($x | ConvertTo-Json -Depth 100), [Text.UTF8Encoding]::new($false)) }
function State($e) { return @{id = $e.ID; rest = [int]$e.RestBehavior; instructions = @($e.Instructions | ForEach-Object { @{bank = $_.Bank; id = $_.ID; layer = $_.Layer; args = [Convert]::ToBase64String($_.ArgData) } }); parameters = @($e.Parameters | ForEach-Object { @{InstructionIndex = $_.InstructionIndex; TargetStartByte = $_.TargetStartByte; SourceStartByte = $_.SourceStartByte; ByteCount = $_.ByteCount; UnkID = $_.UnkID } }) } }
function Ins($bank, $id, [byte[]]$bytes) { return @{bank = $bank; id = $id; layer = $null; args = [Convert]::ToBase64String($bytes) } }
function Patch([byte[]]$template, [int]$offset, [int]$value) { $b = [byte[]]$template.Clone(); [Array]::Copy([BitConverter]::GetBytes($value), 0, $b, $offset, 4); return , $b }

$evd = [SoulsFormats.EMEVD]::Read($Source)
$old = @($evd.Events | Where-Object ID -eq 1900998900); $init = @($evd.Events | Where-Object ID -eq 0)
if ($old.Count -ne 1 -or $init.Count -ne 1) { throw 'events missing' }; $old = $old[0]; $init = $init[0]
$sig = ($old.Instructions | ForEach-Object { "$($_.Bank):$($_.ID)" }) -join ','
if ($sig -cne '2000:2,1001:1,4:5,2003:24,2004:21,4:5,1000:4' -or [int]$old.RestBehavior -ne 1) { throw "retirement recipe changed: $sig" }

# The 490 constructors: contiguous, slot k, (current, previous) = (base+100f+n, current-1), n = 1..98.
$ctorIdx = @(); for ($i = 0; $i -lt $init.Instructions.Count; $i++) { $x = $init.Instructions[$i]; if ($x.Bank -eq 2000 -and $x.ID -eq 0 -and [BitConverter]::ToInt32($x.ArgData, 4) -eq 1900998900) { $ctorIdx += $i } }
if ($ctorIdx.Count -ne 490 -or ($ctorIdx[-1] - $ctorIdx[0]) -ne 489) { throw "constructors not one block: $($ctorIdx.Count)" }
$pairs = @{}
foreach ($i in $ctorIdx) { $a = $init.Instructions[$i].ArgData; $cur = [BitConverter]::ToInt32($a, 8); $prev = [BitConverter]::ToInt32($a, 12); if ($prev -ne $cur - 1) { throw 'pair' }; $pairs[$cur] = $prev }
for ($f = 0; $f -lt 5; $f++) { for ($n = 1; $n -le 98; $n++) { if (-not $pairs.ContainsKey(9402000 + 100 * $f + $n)) { throw "missing tier $f/$n" } } }
$first = $ctorIdx[0]; $last = $ctorIdx[-1]
for ($i = 0; $i -lt $first; $i++) { if ($init.Instructions[$i].Bank -ge 1000 -and $init.Instructions[$i].Bank -lt 2000) { throw 'control flow before block' } }
if (@($init.Parameters | Where-Object { $_.InstructionIndex -ge $first -and $_.InstructionIndex -le $last }).Count) { throw 'parameter on constructor' }

# Templates from the actual file.
$sync = $old.Instructions[0].ArgData; $wait = $old.Instructions[1].ArgData; $remove = $old.Instructions[3].ArgData; $clear = $old.Instructions[4].ArgData; $end = $old.Instructions[6].ArgData
$skipT = @($evd.Events | ForEach-Object { $_.Instructions } | Where-Object { $_.Bank -eq 1004 -and $_.ID -eq 0 -and $_.ArgData.Length -eq 20 -and $_.ArgData[12] -eq 0 -and [BitConverter]::ToInt32($_.ArgData, 16) -eq 1 })[0].ArgData
if (-not $skipT) { throw 'no SKIP IF Character Has SpEffect template' }
function SkipIfMissing([int]$lines, [int]$effect) { $b = Patch $skipT 4 10000; $b = Patch $b 8 $effect; $b[0] = [byte]$lines; return , $b }

$body = @((Ins 2000 2 $sync), (Ins 1001 1 $wait))
for ($f = 0; $f -lt 5; $f++) {
    for ($n = 1; $n -le 98; $n++) {
        $cur = 9402000 + 100 * $f + $n; $prev = $cur - 1
        $body += Ins 1004 0 (SkipIfMissing 3 $cur)    # no tier N+1: skip the next 3
        $body += Ins 1004 0 (SkipIfMissing 2 $prev)   # tier N already off: skip removal
        $body += Ins 2003 24 (Patch $remove 4 $prev)
        $body += Ins 2004 21 (Patch $clear 4 $prev)
    }
    $body += Ins 1001 1 (Patch $wait 0 3)
}
$body += Ins 1000 4 $end
$new = @{id = 1900998900; rest = [int]$old.RestBehavior; instructions = $body; parameters = @() }

$before0 = State $init; $ins0 = @($before0.instructions)
$ctorBytes = [byte[]]::new(12); [Array]::Copy([BitConverter]::GetBytes(0), 0, $ctorBytes, 0, 4); [Array]::Copy([BitConverter]::GetBytes(1900998900), 0, $ctorBytes, 4, 4); [Array]::Copy([BitConverter]::GetBytes(0), 0, $ctorBytes, 8, 4)
$ctor = Ins 2000 0 $ctorBytes
$after0ins = @($ins0[0..($first - 1)]) + @($ctor) + @($ins0[($last + 1)..($ins0.Count - 1)])
$pars0 = @($before0.parameters | ForEach-Object { $p = $_.Clone(); if ($p.InstructionIndex -gt $last) { $p.InstructionIndex -= 489 }; $p })
$after0 = @{id = 0; rest = $before0.rest; instructions = $after0ins; parameters = $pars0 }

$path = "$W/delta/$rel"
[void][IO.Directory]::CreateDirectory((Split-Path $path))
$copy = [SoulsFormats.EMEVD]::Read($Source)
$scan = @($copy.Events | Where-Object ID -eq 1900998900)[0]
$scan.Instructions.Clear()
$scan.Parameters.Clear()
foreach ($i in $body) {
    $ins = [SoulsFormats.EMEVD+Instruction]::new()
    $ins.Bank = $i.bank
    $ins.ID = $i.id
    $ins.ArgData = [Convert]::FromBase64String($i.args)
    $ins.Layer = $i.layer
    $scan.Instructions.Add($ins)
}
$start = @($copy.Events | Where-Object ID -eq 0)[0]
$start.Instructions[$first].ArgData = $ctorBytes
$start.Instructions.RemoveRange($first + 1, 489)
foreach ($p in $start.Parameters) {
    if ($p.InstructionIndex -gt $last) { $p.InstructionIndex -= 489 }
}
$copy.Write($path)
# Readback: only events 0 and 1900998900 differ; the new body is what was asked for.
$check = [SoulsFormats.EMEVD]::Read("$W/delta/$rel")
$a = @{}; foreach ($e in $evd.Events) { $a[[string]$e.ID] = (State $e | ConvertTo-Json -Depth 50 -Compress) }
$diff = @(); foreach ($e in $check.Events) { $s = (State $e | ConvertTo-Json -Depth 50 -Compress); if ($a[[string]$e.ID] -cne $s) { $diff += $e.ID } }
$scan = @($check.Events | Where-Object ID -eq 1900998900)[0]; $e0 = @($check.Events | Where-Object ID -eq 0)[0]
$ctors = @($check.Events | ForEach-Object { $_.Instructions } | Where-Object { $_.Bank -eq 2000 -and $_.ID -eq 0 -and [BitConverter]::ToInt32($_.ArgData, 4) -eq 1900998900 }).Count
$rb = @{events = $check.Events.Count; eventsBefore = $evd.Events.Count; changed = $diff; scanInstructions = $scan.Instructions.Count; scanRest = [int]$scan.RestBehavior; event0Instructions = $e0.Instructions.Count; event0Before = $init.Instructions.Count; constructors = $ctors }
Save "$W/readback.json" $rb
if ($rb.events -ne $rb.eventsBefore -or $diff.Count -ne 2 -or $ctors -ne 1 -or $rb.scanInstructions -ne 2 + 5 * (98 * 4 + 1) + 1 -or $rb.event0Instructions -ne $rb.event0Before - 489) { throw "readback: $($rb | ConvertTo-Json -Compress)" }
"SCAN_BUILT $($rb | ConvertTo-Json -Compress)"
