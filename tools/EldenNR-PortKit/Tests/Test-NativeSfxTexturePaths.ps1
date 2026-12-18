param([Parameter(Mandatory)][string]$Profile,[Parameter(Mandatory)][string]$OutputRoot)
$ErrorActionPreference='Stop';$root=Split-Path (Split-Path (Split-Path $PSScriptRoot -Parent) -Parent) -Parent
$request=@{projectRoot=$root};. "$root/tools/EldenNR-ComponentReplay/owner_common.ps1";Binder-Library
. "$root/tools/EldenNR-PortKit/native_sfx_texture_reuse.ps1"
Need (-not(Test-Path -LiteralPath $OutputRoot)) 'Fresh test output required'
[IO.Directory]::CreateDirectory($OutputRoot)|Out-Null
$p=Get-Content -LiteralPath $Profile -Raw|ConvertFrom-Json;$ctx=Read-NativeSfxTextureProfile $Profile;$rows=@()
foreach($e in $p.models){$proof=Get-Content -LiteralPath $e.patchProof.path -Raw|ConvertFrom-Json;$bytes=[IO.File]::ReadAllBytes($proof.output);$r=Find-NativeSfxTextureReuse $ctx $e.candidateBinder $e.candidateMember $bytes;Need ($r.inverseBytesEqual) 'Real native path-only model rejected';$rows+=@{test=$e.candidateMember;status='PASS'}}
$entry=$p.models[0];$proof=Get-Content -LiteralPath $entry.patchProof.path -Raw|ConvertFrom-Json;$bytes=[IO.File]::ReadAllBytes($proof.output)
function Reject($name,[scriptblock]$code){$rejected=$false;try{&$code|Out-Null}catch{$rejected=$true};Need $rejected "Unsafe case accepted: $name";$script:rows+=@{test=$name;status='PASS'}}
Reject 'stale candidate hash' { $wrong=[byte[]]$bytes.Clone();$wrong[$wrong.Length-1]=$wrong[$wrong.Length-1]-bxor1;Find-NativeSfxTextureReuse (Read-NativeSfxTextureProfile $Profile) $entry.candidateBinder $entry.candidateMember $wrong }
$changed=[byte[]]$bytes.Clone();$changed[$changed.Length-1]=$changed[$changed.Length-1]-bxor1
$proof.outputSha256=HashBytes $changed;$proofPath=Join-Path $OutputRoot 'mutated-proof.json';[IO.File]::WriteAllText($proofPath,($proof|ConvertTo-Json -Depth 12),[Text.UTF8Encoding]::new($false))
$mutated=($p|ConvertTo-Json -Depth 15)|ConvertFrom-Json;$mutated.models[0].candidateSha256=HashBytes $changed;$mutated.models[0].patchProof=@{path=$proofPath;sha256=HashFile $proofPath};$mp=Join-Path $OutputRoot 'mutated-profile.json';[IO.File]::WriteAllText($mp,($mutated|ConvertTo-Json -Depth 15),[Text.UTF8Encoding]::new($false))
Reject 'geometry/storage change with updated pins' {Find-NativeSfxTextureReuse (Read-NativeSfxTextureProfile $mp) $entry.candidateBinder $entry.candidateMember $changed}
$equipment=($p|ConvertTo-Json -Depth 15)|ConvertFrom-Json;$equipment.models[0].candidateBinder='parts/test.partsbnd.dcx';$ep=Join-Path $OutputRoot 'equipment-profile.json';[IO.File]::WriteAllText($ep,($equipment|ConvertTo-Json -Depth 15),[Text.UTF8Encoding]::new($false))
Reject 'equipment scope' {Find-NativeSfxTextureReuse (Read-NativeSfxTextureProfile $ep) 'parts/test.partsbnd.dcx' $entry.candidateMember $bytes}
[IO.File]::WriteAllText((Join-Path $OutputRoot 'tests.json'),(@{status='PASS';tests=$rows}|ConvertTo-Json -Depth 8),[Text.UTF8Encoding]::new($false))
Write-Output "NATIVE_SFX_PATH_TESTS_PASS $($rows.Count)"
