param([Parameter(Mandatory)][string]$RequestPath)
$ErrorActionPreference='Stop'
$request=Get-Content -LiteralPath $RequestPath -Raw|ConvertFrom-Json
. "$PSScriptRoot/owner_common.ps1"
Binder-Library
if($request.mode-eq'create-fixture'){
 $output=[IO.Path]::GetFullPath($request.output)
 $allowed=[IO.Path]::GetFullPath((Join-Path $request.projectRoot 'work')).TrimEnd('\')+'\'
 if($request.fixtureOnly-ne$true-or!$output.StartsWith($allowed,[StringComparison]::OrdinalIgnoreCase)-or(Test-Path -LiteralPath $output)){
  throw 'Fixture Binder requires a new explicitly authorized task Work output'
 }
 $fixture=[SoulsFormats.BND4]::new()
 $fixture.Files.Add([SoulsFormats.BinderFile]::new([SoulsFormats.Binder+FileFlags]2,[int]$request.memberId,[string]$request.memberName,[IO.File]::ReadAllBytes($request.graph)))
 $fixture.Files.Add([SoulsFormats.BinderFile]::new([SoulsFormats.Binder+FileFlags]2,([int]$request.memberId+1),'fixture-preservation.txt',[Text.Encoding]::UTF8.GetBytes('retained fixture member')))
 [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($output))|Out-Null
 $fixture.Write($output)
 $again=[SoulsFormats.BND4]::Read($output)
 if($again.Files.Count-ne2-or(HashBytes $again.Files[0].Bytes)-ne(HashFile $request.graph)-or(HashBytes $again.Files[1].Bytes)-ne(HashBytes $fixture.Files[1].Bytes)){
  throw 'Fixture Binder serialized readback failed'
 }
 return
}
$binder=[SoulsFormats.BND4]::Read($request.target)
if($request.mode -eq 'inspect-members'){
 $directory=[IO.Path]::GetFullPath($request.outputDirectory)
 if(!(Test-InspectionOutput $request.projectRoot $directory)){throw 'Binder inspection outputs must remain in task Work'}
 [IO.Directory]::CreateDirectory($directory)|Out-Null
 $rows=[Collections.Generic.List[object]]::new()
 for($index=0;$index -lt $binder.Files.Count;$index++){
  $member=$binder.Files[$index]
  $row=[ordered]@{index=$index;id=$member.ID;name=$member.Name;flags=[int]$member.Flags;sha256=(HashBytes $member.Bytes);length=$member.Bytes.Length}
  if([IO.Path]::GetExtension($member.Name) -ieq '.hkx'){
   $output=Join-Path $directory ("member-{0:D5}-{1}.hkx" -f $index,$member.ID)
   if([IO.File]::Exists($output)){
    if((HashFile $output) -cne $row.sha256){throw 'Existing inspection member differs'}
   }else{[IO.File]::WriteAllBytes($output,$member.Bytes)}
   $row.path=$output
  }
  $rows.Add($row)
 }
 $result=[ordered]@{schema='EldenNR.BehaviorBinderInventory.v1';inputSha256=(HashFile $request.target);members=@($rows)}
 $report=[IO.Path]::GetFullPath($request.report)
 if(!(Test-InspectionOutput $request.projectRoot $report)){throw 'Binder inventory report must remain in task Work'}
 [IO.File]::WriteAllText($report,($result|ConvertTo-Json -Depth 30),[Text.UTF8Encoding]::new($false))
 return
}
$selected=@($binder.Files|Where-Object ID -eq $request.memberId)
if($selected.Count-ne1){throw 'Route member is missing or ambiguous'}
if($request.mode-eq'extract'){
 [IO.File]::WriteAllBytes($request.graph,$selected[0].Bytes)
 foreach($group in $request.carriers|Group-Object physicalPath){
  $path=$request.inputs.($group.Name);if(!$path){throw "Missing physical carrier owner $($group.Name)"}
  $clips=[SoulsFormats.BND4]::Read($path)
  foreach($row in $group.Group){
   $m=@($clips.Files|Where-Object ID -eq $row.memberId)
   if($m.Count-ne1-or[IO.Path]::GetFileName($m[0].Name)-ne$row.name-or(HashBytes $m[0].Bytes)-ne$row.hash){throw "Physical carrier differs: $($row.name)"}
   [IO.File]::WriteAllBytes((Join-Path $request.carrierDirectory $row.name),$m[0].Bytes)
  }
 }
}elseif($request.mode-eq'pack'){
 $before=@($binder.Files|ForEach-Object {@{ID=$_.ID;Name=$_.Name;Flags=[int]$_.Flags;Sha=HashBytes $_.Bytes}})
 $selected[0].Bytes=[IO.File]::ReadAllBytes($request.graph)
 $binder.Write($request.output)
 $again=[SoulsFormats.BND4]::Read($request.output)
 if($again.Files.Count-ne$before.Count){throw 'Binder member count changed'}
 for($i=0;$i-lt$again.Files.Count;$i++){
  $m=$again.Files[$i];$old=$before[$i];$expected=if($m.ID-eq$request.memberId){HashFile $request.graph}else{$old.Sha}
  if($m.ID-ne$old.ID-or$m.Name-ne$old.Name-or[int]$m.Flags-ne$old.Flags-or(HashBytes $m.Bytes)-ne$expected){throw 'Binder serialized preservation failed'}
 }
}else{throw 'Unsupported route binder operation'}
