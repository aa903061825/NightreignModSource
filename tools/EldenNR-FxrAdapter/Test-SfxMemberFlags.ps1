param([Parameter(Mandatory)][string]$FixtureConfig,[Parameter(Mandatory)][string]$WorkRoot)
$ErrorActionPreference='Stop'
$original=Get-Content $FixtureConfig -Raw|ConvertFrom-Json
[IO.Directory]::CreateDirectory($WorkRoot)|Out-Null;$results=@()
foreach($case in @('stale-container','unknown-field','stale-member-flags','duplicate-selector','occupied-output')){
 $c=Get-Content $FixtureConfig -Raw|ConvertFrom-Json
 $c.output="$WorkRoot\$case.ffxbnd.dcx";$c.report="$WorkRoot\$case.report.json"
 switch($case){
  'stale-container'{$c.inputSha256='0'*64;$expected='Stale input hash'}
  'unknown-field'{$c|Add-Member NoteProperty surprise 1;$expected='Unknown config field'}
  'stale-member-flags'{$c.entries[0].beforeFlags=0;$expected='Selected member preimage differs'}
  'duplicate-selector'{$c.entries=@($c.entries)+@($c.entries[0]);$expected='Duplicate or missing selected member'}
  'occupied-output'{$c.output=$original.output;$expected='Output/report exists'}
 }
 $p="$WorkRoot\$case.config.json";$c|ConvertTo-Json -Depth 8|Set-Content $p
 $rejected=$false;try{& "$PSScriptRoot\Patch-SfxMemberFlags.ps1" -Config $p}catch{if($_.Exception.Message.Contains($expected)){$rejected=$true}else{throw}}
 if(-not$rejected-or(Test-Path $c.report)-or($case-ne'occupied-output'-and(Test-Path $c.output))){throw "Failed rejection: $case"}
 $results+=@{case=$case;pass=$true;expected=$expected}
}
@{status='PASS';negativeCases=$results;positiveRealInputReport=$original.report}|ConvertTo-Json -Depth 6|Set-Content "$WorkRoot\verification.json"
Write-Output 'SFX_FLAGS_REJECTIONS_PASS 5'
