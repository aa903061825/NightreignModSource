[CmdletBinding()]
param([Parameter(Mandatory)][string]$NativeModel,[Parameter(Mandatory)][string]$OutputRoot)
$ErrorActionPreference='Stop';$r=Split-Path (Split-Path (Split-Path $PSScriptRoot -Parent) -Parent) -Parent
$request=@{projectRoot=$r};. "$r\tools\EldenNR-ComponentReplay\owner_common.ps1";Binder-Library
Need (-not(Test-Path $OutputRoot)) 'Use a new test output'
[IO.Directory]::CreateDirectory($OutputRoot)|Out-Null
$raw=[IO.File]::ReadAllBytes($NativeModel);$model=[SoulsFormats.FLVER2]::Read($raw)
Need (@($model.BufferLayouts|Where-Object {$_.Count-gt1-and@($_|Where-Object Stream -ne 0).Count-eq0}).Count-gt0) 'Fixture must expose the original single-stream rejection'
function Binder($p,$bytes,$name){[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($p))|Out-Null;$b=[SoulsFormats.BND4]::new();$b.Files.Add([SoulsFormats.BinderFile]::new([SoulsFormats.Binder+FileFlags]2,200001,$name,$bytes));$b.Write($p)}
Binder "$OutputRoot\base\sfx\native.ffxbnd.dcx" $raw 'W:\CL\sfx\model\original.flver'
Binder "$OutputRoot\same\sfx\candidate.ffxbnd.dcx" $raw 'W:\CL\sfx\model\private.flver'
$model.Nodes[0].Name=$model.Nodes[0].Name+'_changed_fixture';$changed=$model.Write()
Binder "$OutputRoot\changed\sfx\candidate.ffxbnd.dcx" $changed 'W:\CL\sfx\model\private.flver'
Binder "$OutputRoot\equipment\parts\candidate.partsbnd.dcx" $raw 'W:\CL\parts\private.flver'
$rows=@()
foreach($case in @('same','changed','equipment')){
 $report="$OutputRoot\$case.json"
 & "$r\tools\EldenNR-PortKit\assets.ps1" -Candidate "$OutputRoot\$case" -Base "$OutputRoot\base" -Out $report > "$OutputRoot\$case.log"
 $proof=Get-Content $report -Raw -Encoding UTF8|ConvertFrom-Json
 $expected=if($case-eq'same'){'PASS'}else{'FAIL'}
 Need ($proof.result-ceq$expected) ('Unexpected layout result '+$case)
 if($case-eq'same'){Need (@($proof.exactBaseSfxModelReuse).Count-eq1) 'Missing precise byte reuse proof'}
 else{Need (@($proof.items|Where-Object check -eq 'flver-layout').Count-gt0) 'Changed/equipment model must remain rejected'}
 $rows+=@{test=$case;status='PASS';observed=$proof.result}
}
[IO.File]::WriteAllText("$OutputRoot\tests.json",(@{status='PASS';tests=$rows}|ConvertTo-Json -Depth 12),[Text.UTF8Encoding]::new($false))
Write-Output 'EXACT_BASE_SFX_TESTS_PASS 3'
