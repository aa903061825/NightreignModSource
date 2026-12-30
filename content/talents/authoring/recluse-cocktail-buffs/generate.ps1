#Requires -Version 7.2
param([Parameter(Mandatory)][string]$SourcePath)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$work = $PSScriptRoot
$project = (Get-Item -LiteralPath $work).Parent.Parent.Parent.Parent.FullName
$request = @{ projectRoot = $project }
$utf8 = [Text.UTF8Encoding]::new($false)
. "$project\tools\EldenNR-ComponentReplay\owner_common.ps1"
. "$project\tools\EldenNR-ComponentReplay\owner_tae.ps1"
Binder-Library
Add-Type -Path "$project\tools\TaeExactEventEditTool\src\bin\Release\net8.0\TaeExactEventEditTool.dll"

$owner = 'chr/c0000.anibnd.dcx'
$sourcePath = (Resolve-Path -LiteralPath $SourcePath).Path
$baseSha = '57bf247fea38274c1607f14ba672b6c9a21865ab17fdecb8beb9836e96272115'
$policy = 'FULL_EVENT_GROUP_LAYOUT_V2'
$ports = 29,4,16,103,104,26,107,22,11,31,32
Need ((HashFile $sourcePath) -ceq $baseSha) 'Unexpected source anibnd'
$binder = [SoulsFormats.BND4]::Read($sourcePath)

function Get-FrameNumber([single]$seconds) {
    $frame = [Math]::Round(30.0 * $seconds)
    Need ([Math]::Abs(30.0 * $seconds - $frame) -lt 0.0001) "Off-grid time $seconds"
    return [int]$frame
}

function Set-CastWindows($tae, [int]$number, [int]$fireId) {
    $wind = @($tae.Animations | Where-Object ID -eq 45000)
    $fire = @($tae.Animations | Where-Object ID -eq $fireId)
    Need ($wind.Count -eq 1 -and $fire.Count -eq 1) "a$number missing cast"
    $jt93 = @($wind[0].Events | Where-Object Type -eq 300)
    Need ($jt93.Count -eq 1) "a$number unexpected windup"
    $template = $jt93[0].GetParameterBytes($false)
    Need ([Convert]::ToHexString($template) -ceq '5D000500000000000000803FFFFFFFFF') "a$number unexpected JT93"
    $jt93[0].StartTime = [single]([Math]::Max(5, (Get-FrameNumber $jt93[0].EndTime) - 25) / 30.0)

    # a536 breath keeps its fire action unchanged (Type 0 cancels at f72 since the ERR cast-speed
    # task); no judge-5 window fits after the f112 stream end and before f72, and delaying f72 slows the breath.
    if ($number -eq 536) { return }
    $action = $fire[0]
    $flags = @{}
    $original = @{}
    $dex = @{}
    $floor = 0
    foreach ($event in $action.Events) {
        $bytes = $event.GetParameterBytes($false)
        if ($event.Type -in 64,2,1009) {
            # Complete all shots (including continuous BulletBehavior) and the mixcraft reset.
            $floor = [Math]::Max($floor, (Get-FrameNumber $event.EndTime))
        } elseif ($event.Type -eq 0) {
            $jt = [BitConverter]::ToInt32($bytes, 0)
            if ($jt -in 87,106) {
                $floor = [Math]::Max($floor, (Get-FrameNumber $event.StartTime))
            }
            if ($jt -in $ports) { $flags.Add($jt, $event) }
        } elseif ($event.Type -eq 300) {
            $jt = [int][BitConverter]::ToInt16($bytes, 0)
            $judge = [BitConverter]::ToInt16($bytes, 2)
            Need ($jt -in $ports -and $judge -in 1,2,5) "a$number unexpected JT $jt/$judge"
            if ($judge -eq 5) { $dex.Add($jt, $event) } else { $original.Add($jt, $event) }
        }
    }
    Need ($flags.Count -eq 11 -and $original.Count -eq 11) "a$number incomplete cancel set"
    # The six ERR flags at f72 overlap both f43..112 breath streams. Use each original
    # equip-load window's end, leaving those windows, the input flags and the streams intact.
    if ($number -eq 536) {
        foreach ($jt in 29,4,16,103,104,26) {
            Need ((Get-FrameNumber $flags[$jt].StartTime) -eq 72) "a536 unexpected JT $jt"
            $flags[$jt].StartTime = $original[$jt].EndTime
        }
    }
    $width = [Math]::Min(18, [int][Math]::Round((Get-FrameNumber $flags[29].StartTime) / 4.0))
    foreach ($jt in $ports) {
        $end = $flags[$jt].StartTime
        $to = Get-FrameNumber $end
        $from = [Math]::Max($floor, $to - $width)
        Need ($from -lt $to) "a$number JT $jt has no safe window"
        $start = [single]($from / 30.0)
        if ($dex.ContainsKey($jt)) {
            $e = $dex[$jt]
            Need ($number -eq 527 -and $e.EndTime -eq $end) "Unexpected existing judge 5 a$number JT $jt"
            $e.StartTime = $start
        } else {
            # Take judge 5 from this file's JT93 and the group from the corresponding cancel.
            $payload = [byte[]]$template.Clone()
            [BitConverter]::GetBytes([int16]$jt).CopyTo($payload, 0)
            $e = [SoulsFormats.TAE+Event]::new($start, $end, 300, $jt93[0].Unk04, $payload, $false)
            $e.Group = $original[$jt].Group.GetClone()
            $action.EventGroups.Add($e.Group)
            $action.Events.Add($e)
        }
    }
}

$payloads = [ordered]@{}
$changes = @(foreach ($n in 525..538) {
    $key = "a$n"
    $file = "$key.tae"
    $member = @($binder.Files | Where-Object { [IO.Path]::GetFileName($_.Name) -ceq $file })
    Need ($member.Count -eq 1) "Missing or ambiguous $file"
    $m = $member[0]
    $before = [SoulsFormats.TAE]::Read($m.Bytes)
    $edited = [SoulsFormats.TAE]::Read($m.Bytes)
    $fireId = if ($n -eq 532) { 45011 } else { 45010 }
    Set-CastWindows $edited $n $fireId
    $data = [EldenNR.ExactTaeParameterLayout]::Write($edited)
    $after = [SoulsFormats.TAE]::Read($data)
    Need (Private-TaeHeaderEqual (Private-TaeHeader $before) (Private-TaeHeader $after)) "$file header changed"
    Need ($before.Animations.Count -eq $after.Animations.Count) "$file action count changed"
    $actions = @(for ($i = 0; $i -lt $before.Animations.Count; $i++) {
        $a = $before.Animations[$i]
        $b = $after.Animations[$i]
        Need ($a.ID -eq $b.ID) "$file action order changed"
        $left = Action-Hash $before $a $policy
        $right = Action-Hash $after $b $policy
        if ($left -cne $right) { [ordered]@{id = [long]$a.ID; before = $left; after = $right} }
    })
    $scope = if ($n -eq 536) { '45000' } else { "45000,$fireId" }
    Need (($actions.id -join ',') -ceq $scope) "$file unexpected action scope"
    $path = Join-Path $work "assets/$file"
    $payloads[$path] = $data
    [ordered]@{memberId=$m.ID; file=$file; actions=$actions}
})

# Never write through a previous payload's hard link.
[void][IO.Directory]::CreateDirectory((Join-Path $work 'assets'))
foreach ($path in $payloads.Keys) {
    $tmp = "$path.$PID.tmp"
    [IO.File]::WriteAllBytes($tmp, $payloads[$path])
    [IO.File]::Move($tmp, $path, $true)
}
$fragment = Join-Path $work 'tae-actions.json'
[IO.File]::WriteAllText("$fragment.$PID.tmp", (ConvertTo-Json -InputObject $changes -Depth 12) + [Environment]::NewLine, $utf8)
[IO.File]::Move("$fragment.$PID.tmp", $fragment, $true)
Write-Output "Wrote $($changes.Count) loose TAE members and tae-actions.json"
