[CmdletBinding()]
param(
 [Parameter(Mandatory=$true)][string]$Source,
 [Parameter(Mandatory=$true)][string]$Compressed,
 [Parameter(Mandatory=$true)][string]$RoundtripReport,
 [Parameter(Mandatory=$true)][string]$OutputRoot
)
$ErrorActionPreference='Stop'
if(-not $env:ELDENNR_TEST_WORK){throw 'ELDENNR_TEST_WORK is required.'}
$root=[IO.Path]::GetFullPath($OutputRoot)
if(-not $root.StartsWith([IO.Path]::GetFullPath($env:ELDENNR_TEST_WORK),[StringComparison]::OrdinalIgnoreCase)){throw 'Test output must be inside ELDENNR_TEST_WORK.'}
if(Test-Path $root){throw 'Use a new output directory.'}
[IO.Directory]::CreateDirectory($root)|Out-Null
$tool=Join-Path (Split-Path $PSScriptRoot) 'bin/Release/net8.0/BinderMergeTool.exe'
$r=Get-Content -LiteralPath $RoundtripReport -Raw -Encoding utf8|ConvertFrom-Json
$sourceHash=(Get-FileHash -LiteralPath $Source).Hash.ToLowerInvariant()
$outputHash=(Get-FileHash -LiteralPath $Compressed).Hash.ToLowerInvariant()
if($r.Status-ne'PASS'-or-not$r.AllDecodedPayloadsEqual-or-not$r.NamesIdsOrderPreserved-or-not$r.HeaderPreserved-or-not$r.SourceUnchanged){throw 'Invalid full roundtrip evidence.'}
if($sourceHash-ne$r.InputSha256-or$outputHash-ne$r.OutputSha256){throw 'Roundtrip evidence does not match actual files.'}
$results=@()
foreach($case in @(@('same-path',$Source),@('existing-output',$Compressed))){
 $p=[Diagnostics.ProcessStartInfo]::new($tool);$p.UseShellExecute=$false;$p.RedirectStandardOutput=$true;$p.RedirectStandardError=$true
 foreach($arg in @('storagecompress',$Source,$case[1],(Join-Path $root ($case[0]+'.json')))){$p.ArgumentList.Add($arg)}
 $proc=[Diagnostics.Process]::Start($p);$o=$proc.StandardOutput.ReadToEndAsync();$e=$proc.StandardError.ReadToEndAsync()
 if(-not$proc.WaitForExit(15000)){ $proc.Kill();throw 'Tool refusal fixture timed out.' }
 [IO.File]::WriteAllText((Join-Path $root ($case[0]+'.log')),$o.Result+$e.Result,[Text.UTF8Encoding]::new($false))
 if($proc.ExitCode-eq0){throw 'Unsafe overwrite was not rejected.'}
 if(Test-Path (Join-Path $root ($case[0]+'.json'))){throw 'Refused operation wrote a success report.'}
 $results+=@{case=$case[0];refused=$true;exitCode=$proc.ExitCode};$proc.Dispose()
}
if((Get-FileHash -LiteralPath $Source).Hash.ToLowerInvariant()-ne$sourceHash-or(Get-FileHash -LiteralPath $Compressed).Hash.ToLowerInvariant()-ne$outputHash){throw 'A refusal modified a protected fixture.'}
$result=@{status='PASS';sourceSha256=$sourceHash;outputSha256=$outputHash;fullRealInputRoundtripMembers=$r.MemberCount;negativeCases=$results;gameplayVerified=$false}
[IO.File]::WriteAllText((Join-Path $root 'verification.json'),($result|ConvertTo-Json -Depth 8),[Text.UTF8Encoding]::new($false))
$result|ConvertTo-Json -Depth 8 -Compress
