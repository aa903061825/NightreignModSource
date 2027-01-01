# a630: the chain markers begin two frames before the R1 window, the clips without FP give the same markers.
# a318: the burst of Rellana's Twin Blades beside the other weapons' shots, judges 6033 / 6034, only while state 64 is on.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Blade,
    [Parameter(Mandatory)][string]$Leap,
    [Parameter(Mandatory)][string]$SoulsFormatsDll,
    [Parameter(Mandatory)][string]$OutputDirectory
)
$ErrorActionPreference = 'Stop'
Add-Type -LiteralPath (Resolve-Path -LiteralPath $SoulsFormatsDll).Path
$OutputDirectory = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
if (Test-Path -LiteralPath $OutputDirectory) { throw "Output already exists: $OutputDirectory" }
$null = New-Item -ItemType Directory $OutputDirectory
function Read-Tae($path) { [SoulsFormats.TAE]::Read([IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $path).Path)) }
function Get-Animation($tae, $id) { $a = @($tae.Animations | Where-Object ID -eq $id); if ($a.Count -ne 1) { throw "animation $id" }; $a[0] }
function Get-Int($event, $offset) { [BitConverter]::ToInt32($event.GetParameterBytes($false), $offset) }
function Save-Tae($tae, $name) {
    $data = $tae.Write(); if ($data -isnot [byte[]]) { $data = $data.ToArray() }
    $path = Join-Path $OutputDirectory $name
    [IO.File]::WriteAllBytes($path, $data)
    Get-FileHash -LiteralPath $path
}

$t = Read-Tae $Blade
# clip, marker before, marker after, new end (0 keeps it)
foreach ($r in @((40060, 8000525, 8000525, 0), (40000, 8000526, 8000526, 0), (40065, 100054, 8000525, 0), (40005, 100055, 8000526, 2.0))) {
    $id, $from, $to, $end = $r
    $a = Get-Animation $t $id
    $e = @($a.Events | Where-Object { $_.Type -in 66, 67 -and (Get-Int $_ 0) -eq $from })
    $c = @($a.Events | Where-Object { $_.Type -eq 0 -and (Get-Int $_ 0) -eq 115 })   # the R1 window
    if ($e.Count -ne 1 -or $c.Count -ne 1 -or [Math]::Abs($c[0].StartTime - $e[0].StartTime) -gt .002) { throw "marker $id" }
    $e = $e[0]
    $p = [byte[]]$e.GetParameterBytes($false).Clone()
    [BitConverter]::GetBytes([int]$to).CopyTo($p, 0)
    $stop = if ($end) { [single]$end } else { $e.EndTime }
    $x = [SoulsFormats.TAE+Event]::new([single]([Math]::Round($c[0].StartTime * 30 - 2) / 30), $stop, $e.Type, $e.Unk04, $p, $false)
    $x.Group = $e.Group
    $a.Events[$a.Events.IndexOf($e)] = $x
}
Save-Tae $t 'a630.tae'

$t = Read-Tae $Leap
# clip, judge of the event to copy, new judge
foreach ($r in @((500020, 6021, 6033), (500023, 6021, 6033), (500031, 6021, 6033), (500025, 6021, 6033), (500026, 6021, 6033), (500027, 6021, 6033), (500021, 6038, 6034), (500022, 6038, 6034))) {
    $id, $like, $judge = $r
    $a = Get-Animation $t $id
    $e = @($a.Events | Where-Object { $_.Type -eq 2 -and (Get-Int $_ 8) -eq $like })
    if ($e.Count -ne 1) { throw "donor $id" }
    $e = $e[0]
    $p = [byte[]]$e.GetParameterBytes($false).Clone()
    if ([BitConverter]::ToUInt16($p, 14) -ne 31960) { throw "state $id" }
    [BitConverter]::GetBytes([int]85).CopyTo($p, 0)          # dummy poly on the body
    [BitConverter]::GetBytes([int]$judge).CopyTo($p, 8)
    [BitConverter]::GetBytes([uint16]64).CopyTo($p, 14)
    $x = [SoulsFormats.TAE+Event]::new($e.StartTime, $e.EndTime, 2, $e.Unk04, $p, $false)
    $x.Group = $e.Group
    $a.Events.Add($x)
}
Save-Tae $t 'a318.tae'
