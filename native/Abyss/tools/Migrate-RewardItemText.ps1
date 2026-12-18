[CmdletBinding()]
param([Parameter(Mandatory)][string]$InputFile,[Parameter(Mandatory)][string]$OutputFile,[Parameter(Mandatory)][string]$PhysicalPath,[Parameter(Mandatory)][string]$WorkRoot,[int]$SeedId,[int]$MarkerId,[ValidateSet('zhocn','engus')][string]$Language)
$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false)
[void][Runtime.InteropServices.NativeLibrary]::Load((Join-Path $env:ABYSS_GAME 'oo2core_9_win64.dll'))
Add-Type -Path $env:ABYSS_SOULSFORMATS
if($SeedId-le0-or$SeedId-ge0x7fffff-or$MarkerId-le0-or$MarkerId-ge0x7fffff-or$SeedId-eq$MarkerId){throw 'Goods IDs do not fit the native ordinary item codec'}
$before=[SoulsFormats.BND4]::Read($InputFile)
$tasks=@();$ids=@($SeedId,$MarkerId)
foreach($m in $before.Files){
 if([IO.Path]::GetFileName($m.Name)-notmatch '^Goods(Name|Info|Caption)(?:_dlc01)?\.fmg$'){continue}
 $fmg=[SoulsFormats.FMG]::Read($m.Bytes)
 foreach($id in $ids){if(@($fmg.Entries|Where-Object ID -eq $id).Count){throw 'Reserved text ID already exists'}}
 $isName=$m.Name-match 'GoodsName'
 $seed=if($Language-eq'zhocn'){if($isName){'黄金种子'}else{'使用后，获得潜在能力'}}else{if($isName){'Golden Seed'}else{'Use to acquire a latent power.'}}
 $marker=if($Language-eq'zhocn'){if($isName){'潜在能力'}else{'获得潜在能力'}}else{if($isName){'Latent Power'}else{'Acquire a latent power.'}}
 $tasks+=@{kind='FMG_ROWS';componentId='Abyss-NativeRewardItems-v10r1';componentRoot=$WorkRoot;spec=@{memberId=$m.ID;memberName=$m.Name;rows=@(@{id=$SeedId;occurrence=0;beforeExists=$false;before=$null;afterExists=$true;after=$seed},@{id=$MarkerId;occurrence=0;beforeExists=$false;before=$null;afterExists=$true;after=$marker})}}
}
if($tasks.Count-ne6){throw 'Expected all six actual Goods text consumers'}
$request=@{physicalPath=$PhysicalPath;targetFile=$InputFile;outputFile=$OutputFile;inspectOnly=$false;tasks=$tasks}
$requestPath=Join-Path $WorkRoot "$Language-text-request.json"
$request|ConvertTo-Json -Depth 20|Set-Content $requestPath -Encoding UTF8
& "$PSScriptRoot/Write-GoodsText.ps1" -RequestPath $requestPath -ReportPath "$WorkRoot/$Language-text-owner-report.json" *> "$WorkRoot/$Language-text-owner.log"
if(-not$?){throw 'Semantic text owner application failed'}
$report=Get-Content "$WorkRoot/$Language-text-owner-report.json" -Raw -Encoding UTF8|ConvertFrom-Json
if($report.status-ne'APPLIED'-or$report.applied-ne12-or$report.writes-ne1){throw 'Text write result mismatch'}
$after=[SoulsFormats.BND4]::Read($OutputFile)
if($before.Files.Count-ne$after.Files.Count){throw 'Binder structure changed'}
$added=0;$preserved=0
for($i=0;$i-lt$before.Files.Count;$i++){
 $a=$before.Files[$i];$b=$after.Files[$i]
 if($a.ID-ne$b.ID-or$a.Name-cne$b.Name-or$a.Flags-ne$b.Flags){throw 'Binder member identity changed'}
 $task=@($tasks|Where-Object {$_.spec.memberId-eq$a.ID})
 if(-not$task.Count){if(([Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($a.Bytes))-cne[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($b.Bytes)))){throw 'Unrelated FMG changed'};continue}
 $fa=[SoulsFormats.FMG]::Read($a.Bytes);$fb=[SoulsFormats.FMG]::Read($b.Bytes)
 $ar=@($fa.Entries|ForEach-Object {@{id=$_.ID;text=$_.Text}})|ConvertTo-Json -Compress
 $br=@($fb.Entries|Where-Object ID -notin $ids|ForEach-Object {@{id=$_.ID;text=$_.Text}})|ConvertTo-Json -Compress
 if($ar-cne$br-or$fa.Version-ne$fb.Version-or$fa.BigEndian-ne$fb.BigEndian){throw 'Existing FMG rows or serialization settings changed'}
 foreach($row in $task[0].spec.rows){$actual=@($fb.Entries|Where-Object ID -eq $row.id);if($actual.Count-ne1-or$actual[0].Text-cne$row.after){throw 'New text readback mismatch'};$added++}
 $preserved+=$fa.Entries.Count
}
@{status='PASS';input=$InputFile;output=$OutputFile;physicalPath=$PhysicalPath;inputSha256=(Get-FileHash $InputFile).Hash.ToLowerInvariant();outputSha256=(Get-FileHash $OutputFile).Hash.ToLowerInvariant();newEntries=$added;existingEntriesUnchanged=$preserved;ordinaryNativeIds=$ids}|ConvertTo-Json -Depth 8|Set-Content "$WorkRoot/$Language-text-readback.json" -Encoding UTF8
'TEXT_MIGRATION_PASS '+$Language+' new='+$added
