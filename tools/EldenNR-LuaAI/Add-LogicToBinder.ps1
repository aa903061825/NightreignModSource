param([Parameter(Mandatory)][string]$ConfigPath,[Parameter(Mandatory)][string]$ReportPath)
$ErrorActionPreference='Stop'
$cfg=Get-Content -LiteralPath $ConfigPath -Raw | ConvertFrom-Json
$toolRoot=Split-Path -Parent $PSScriptRoot
$runtime=Join-Path $toolRoot 'EldenNR-MapEnemyPlacementTool/bin/Release/net10.0'
Add-Type -Path (Join-Path $runtime 'Andre.SoulsFormats.dll')
$sourcePath=[IO.Path]::GetFullPath($cfg.sourceBinder)
$outputPath=[IO.Path]::GetFullPath($cfg.outputBinder)
if ($sourcePath -eq $outputPath -or (Test-Path -LiteralPath $outputPath)) {throw 'Output must be new and separate.'}
$oldDir=[Environment]::CurrentDirectory
try {
 [Environment]::CurrentDirectory=$runtime
 $binder=[SoulsFormats.BND4]::Read($sourcePath)
 $before=@{}
 foreach ($f in $binder.Files) {$before[$f.ID]=@{name=$f.Name;hash=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($f.Bytes.ToArray()))}}
 $infoFile=@($binder.Files | Where-Object {$_.Name.EndsWith('.luainfo')})
 $gnlFile=@($binder.Files | Where-Object {$_.Name.EndsWith('.luagnl')})
 if ($infoFile.Count -ne 1 -or $gnlFile.Count -ne 1) {throw 'Exactly one LUAINFO and LUAGNL required.'}
 $info=[SoulsFormats.LUAINFO]::Read($infoFile[0].Bytes.ToArray())
 $gnl=[SoulsFormats.LUAGNL]::Read($gnlFile[0].Bytes.ToArray())
 $oldGoals=@($info.Goals | ForEach-Object {$_ | ConvertTo-Json -Compress})
 $oldGlobals=@($gnl.Globals)
 if (@($info.Goals | Where-Object ID -eq $cfg.logicId).Count -gt 0) {throw 'Goal ID collision.'}
 if ($before.ContainsKey([int]$cfg.memberId)) {throw 'Binder member ID collision.'}
 $info.Goals.Add([SoulsFormats.LUAINFO+Goal]::new([int]$cfg.logicId,[string]$cfg.logicFunction,$false,$true,[string]$cfg.interruptFunction))
 foreach ($name in @($cfg.logicFunction,$cfg.interruptFunction)) {
   if ($gnl.Globals.Contains($name)) {throw 'Global name collision.'}
   $gnl.Globals.Add([string]$name)
 }
 $infoFile[0].Bytes=$info.Write()
 $gnlFile[0].Bytes=$gnl.Write()
 $member=[SoulsFormats.BinderFile]::new()
 $member.ID=[int]$cfg.memberId
 $member.Name=[string]$cfg.memberName
 $member.Flags=[SoulsFormats.Binder+FileFlags]::Flag1
 $member.Bytes=[IO.File]::ReadAllBytes([IO.Path]::GetFullPath($cfg.bytecode))
 $binder.Files.Add($member)
 $binder.Files.Sort([Comparison[SoulsFormats.BinderFile]]{param($a,$b) $a.ID.CompareTo($b.ID)})
 New-Item -ItemType Directory -Path (Split-Path -Parent $outputPath) -Force | Out-Null
 $binder.Write($outputPath)
 $back=[SoulsFormats.BND4]::Read($outputPath)
 if ($back.Files.Count -ne $before.Count+1) {throw 'Member count mismatch.'}
 foreach ($f in $back.Files) {
   if ($f.ID -in @($infoFile[0].ID,$gnlFile[0].ID,$cfg.memberId)) {continue}
   if ($f.Name -ne $before[$f.ID].name -or [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($f.Bytes.ToArray())) -ne $before[$f.ID].hash) {throw "Changed unrelated member $($f.ID)"}
 }
 $infoBack=[SoulsFormats.LUAINFO]::Read((@($back.Files | Where-Object ID -eq $infoFile[0].ID)[0].Bytes.ToArray()))
 $gnlBack=[SoulsFormats.LUAGNL]::Read((@($back.Files | Where-Object ID -eq $gnlFile[0].ID)[0].Bytes.ToArray()))
 if ($infoBack.Goals.Count -ne $oldGoals.Count+1 -or $gnlBack.Globals.Count -ne $oldGlobals.Count+2) {throw 'Registry count mismatch.'}
 for($i=0;$i -lt $oldGoals.Count;$i++) {if (($infoBack.Goals[$i] | ConvertTo-Json -Compress) -ne $oldGoals[$i]) {throw 'Existing goal changed.'}}
 for($i=0;$i -lt $oldGlobals.Count;$i++) {if ($gnlBack.Globals[$i] -ne $oldGlobals[$i]) {throw 'Existing global changed.'}}
 if ($infoBack.Goals[-1].Name -ne $cfg.logicFunction -or $infoBack.Goals[-1].ID -ne $cfg.logicId) {throw 'Added goal mismatch.'}
 $compiledBack=@($back.Files | Where-Object ID -eq $cfg.memberId)[0]
 if ([Convert]::ToHexString($compiledBack.Bytes.ToArray()) -ne [Convert]::ToHexString($member.Bytes.ToArray())) {throw 'Compiled script changed on write.'}
 @{status='PASS';source=$sourcePath;output=$outputPath;logicId=$cfg.logicId;existingGoalsPreserved=$oldGoals.Count;existingGlobalsPreserved=$oldGlobals.Count;unrelatedMembersPreserved=$before.Count-2;bytecodeReadback=$true;gameplayVerified=$false} | ConvertTo-Json | Set-Content -LiteralPath $ReportPath -Encoding utf8
 Write-Output 'PASS: Lua logic registered and binder readback preserved unrelated members.'
} finally {[Environment]::CurrentDirectory=$oldDir}
