[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$RequestPath,[Parameter(Mandatory=$true)][string]$ReportPath)
$ErrorActionPreference='Stop'
$root=Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$lib=Join-Path $root 'tools/BinderMergeTool/bin/Release/net8.0'
[void][Runtime.InteropServices.NativeLibrary]::Load((Join-Path $lib 'oo2core_9_win64.dll'))
Add-Type -Path (Join-Path $lib 'SoulsFormats.dll')
function Hash([byte[]]$bytes) { [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes)).ToLowerInvariant() }
function Need($condition,$message) { if(-not $condition) { throw $message } }
$request=Get-Content -Raw -LiteralPath $RequestPath|ConvertFrom-Json
Need ($request.schema-eq'EldenNR.NativeAnimationAppend.v1') 'Unknown request schema'
Need (-not(Test-Path -LiteralPath $request.outputBinder)-and-not(Test-Path -LiteralPath $ReportPath)) 'Output/report must be fresh'
$raw=[IO.File]::ReadAllBytes($request.sourceBinder)
Need ((Hash $raw)-eq$request.expectedSourceSha256) 'Source Binder hash differs'
$binder=[SoulsFormats.BND4]::Read($raw)
$members=@($binder.Files|Where-Object { [IO.Path]::GetFileName($_.Name)-ceq$request.memberName })
Need ($members.Count-eq1) 'TAE member missing/ambiguous'
$member=$members[0];$originalTAE=$member.Bytes.Clone();$tae=[SoulsFormats.TAE]::Read($originalTAE)
$canonicalBefore=Hash $tae.Write();$originalIds=@($tae.Animations.ID)
$added=@()
foreach($spec in @($request.animations)) {
 $source=[SoulsFormats.TAE]::Read($originalTAE)
 $sourceAnimation=@($source.Animations|Where-Object ID -eq ([long]$spec.sourceId))
 Need ($sourceAnimation.Count-eq1) 'Native source animation missing/ambiguous'
 Need (@($tae.Animations|Where-Object ID -eq ([long]$spec.targetId)).Count-eq0) 'Target animation already exists'
 $sourceAnimation=$sourceAnimation[0]
 $clone=$sourceAnimation
 $clone.ID=[long]$spec.targetId
 $logicalImport=$null
 if($spec.PSObject.Properties['logicalImportAnimationId']) {
  Need ($sourceAnimation.MiniHeader-is[SoulsFormats.TAE+Animation+AnimMiniHeader+ImportOtherAnim]-and$sourceAnimation.MiniHeader.ImportFromAnimID-eq[int]$spec.expectedLogicalImportAnimationId) 'Source logical alias differs'
  Need ([int]$spec.logicalImportAnimationId-gt0) 'Logical alias target must be positive'
  # Native NPC aliases can carry their own source event list. Clone that list
  # exactly; the complete inverse below proves no new event ownership was added.
  $header=[SoulsFormats.TAE+Animation+AnimMiniHeader+ImportOtherAnim]::new()
  $header.ImportFromAnimID=[int]$spec.logicalImportAnimationId;$header.Unknown=$sourceAnimation.MiniHeader.Unknown;$header.IsNullHeader=$sourceAnimation.MiniHeader.IsNullHeader
  $logicalImport=[int]$spec.logicalImportAnimationId
 } else {
  Need ($sourceAnimation.MiniHeader-is[SoulsFormats.TAE+Animation+AnimMiniHeader+Standard]) 'A logical alias requires an explicit logical import mapping'
  $header=[SoulsFormats.TAE+Animation+AnimMiniHeader+Standard]::new()
  $header.ImportsHKX=$true;$header.ImportHKXSourceAnimID=[int]$spec.physicalSourceId
  $header.IsLoopByDefault=$sourceAnimation.MiniHeader.IsLoopByDefault
  $header.AllowDelayLoad=$sourceAnimation.MiniHeader.AllowDelayLoad
  $header.IsNullHeader=$sourceAnimation.MiniHeader.IsNullHeader
 }
 $clone.MiniHeader=$header
 $edits=@();$selected=[Collections.Generic.HashSet[string]]::new()
 if($spec.PSObject.Properties['int32Edits']) { foreach($edit in @($spec.int32Edits)) {
  Need (-not$tae.BigEndian) 'Int32 event edits require little-endian native TAE'
  $index=[int]$edit.eventIndex;$offset=[int]$edit.offset
  Need ($index-ge0-and$index-lt$clone.Events.Count-and$selected.Add("${index}:$offset")) 'Invalid or duplicate source event field'
  $event=$clone.Events[$index];$payload=$event.GetParameterBytes($tae.BigEndian)
  Need ($event.Type-eq[int]$edit.type-and(Hash $payload)-eq$edit.expectedParameterSha256) 'Source event payload pin differs'
  Need ($offset-ge0-and$offset+4-le$payload.Length-and[BitConverter]::ToInt32($payload,$offset)-eq[int]$edit.before) 'Int32 event preimage differs'
  [Array]::Copy([BitConverter]::GetBytes([int]$edit.after),0,$payload,$offset,4)
  $event.SetParameterBytes($tae.BigEndian,$payload,$false)
  $edits+=@{eventIndex=$index;type=[int]$edit.type;offset=$offset;before=[int]$edit.before;after=[int]$edit.after;expectedParameterSha256=$edit.expectedParameterSha256}
 } }
 $tae.Animations.Add($clone)
 $added+=@{sourceId=[long]$spec.sourceId;targetId=[long]$spec.targetId;physicalSourceId=[int]$spec.physicalSourceId;logicalImportAnimationId=$logicalImport;events=$clone.Events.Count;groups=$clone.EventGroups.Count;int32Edits=$edits}
}
Need ($added.Count-gt0) 'No animations selected'
$tae.Animations.Sort([Comparison[SoulsFormats.TAE+Animation]]{param($a,$b)$a.ID.CompareTo($b.ID)})
$serialized=$tae.Write();$fresh=[SoulsFormats.TAE]::Read($serialized)
foreach($item in $added) {
 $got=@($fresh.Animations|Where-Object ID -eq $item.targetId)[0]
 $src=@(([SoulsFormats.TAE]::Read($originalTAE)).Animations|Where-Object ID -eq $item.sourceId)[0]
 Need ($got.Events.Count-eq$src.Events.Count-and$got.EventGroups.Count-eq$src.EventGroups.Count) 'Native event/group count differs'
 if($null-ne$item.logicalImportAnimationId) {
  Need ($got.MiniHeader-is[SoulsFormats.TAE+Animation+AnimMiniHeader+ImportOtherAnim]-and$got.MiniHeader.ImportFromAnimID-eq$item.logicalImportAnimationId) 'Logical alias readback differs'
 } else {
  Need ($got.MiniHeader.ImportsHKX-and$got.MiniHeader.ImportHKXSourceAnimID-eq$item.physicalSourceId) 'Physical import differs'
  Need ($got.MiniHeader.IsLoopByDefault-eq$src.MiniHeader.IsLoopByDefault-and$got.MiniHeader.AllowDelayLoad-eq$src.MiniHeader.AllowDelayLoad-and$got.MiniHeader.IsNullHeader-eq$src.MiniHeader.IsNullHeader) 'Native loop/delay/null flags differ'
 }
 foreach($edit in @($item.int32Edits)) {
  $event=$got.Events[$edit.eventIndex];$native=$src.Events[$edit.eventIndex]
  $expected=$native.GetParameterBytes($tae.BigEndian);$actual=$event.GetParameterBytes($tae.BigEndian)
  Need ((Hash $expected)-eq$edit.expectedParameterSha256-and$event.Type-eq$edit.type) 'Event readback source differs'
  [Array]::Copy([BitConverter]::GetBytes([int]$edit.after),0,$expected,[int]$edit.offset,4)
  Need ((Hash $actual)-eq(Hash $expected)) 'Declared event field readback differs'
  # Undo only the declared field, retaining every other payload byte for the complete inverse.
  [Array]::Copy([BitConverter]::GetBytes([int]$edit.before),0,$actual,[int]$edit.offset,4)
  $event.SetParameterBytes($tae.BigEndian,$actual,$false)
 }
 # Compare complete source events and group topology through canonical TAE
 # serialization after restoring only the explicitly changed ID/header.
 $got.ID=$src.ID;$got.MiniHeader=$src.MiniHeader;$got.AnimFileName=$src.AnimFileName
 $srcContainer=[SoulsFormats.TAE]::Read($originalTAE)
 $at=$srcContainer.Animations.FindIndex([Predicate[SoulsFormats.TAE+Animation]]{param($a)$a.ID-eq$item.sourceId})
 $srcContainer.Animations[$at]=$got
 Need ((Hash $srcContainer.Write())-eq$canonicalBefore) 'Appended native action event/group semantics differ'
 $got.ID=$item.targetId
}
foreach($item in $added) { $index=$fresh.Animations.FindIndex([Predicate[SoulsFormats.TAE+Animation]]{param($a)$a.ID-eq$item.targetId});$fresh.Animations.RemoveAt($index) }
Need ((Hash $fresh.Write())-eq$canonicalBefore) 'Original animations or TAE metadata changed'
$member.Bytes=$serialized
$bytes=$binder.Write($binder.Compression)
$read=[SoulsFormats.BND4]::Read($bytes)
Need ($read.Files.Count-eq$binder.Files.Count) 'Binder members changed'
for($i=0;$i-lt$binder.Files.Count;$i++) {
 $a=$binder.Files[$i];$b=$read.Files[$i]
 Need ($a.ID-eq$b.ID-and$a.Name-ceq$b.Name-and$a.Flags-eq$b.Flags-and$a.CompressionType-eq$b.CompressionType-and(Hash $a.Bytes)-eq(Hash $b.Bytes)) 'Binder identity or member bytes changed'
}
[void][IO.Directory]::CreateDirectory((Split-Path $request.outputBinder))
[IO.File]::WriteAllBytes($request.outputBinder,$bytes)
$disk=[SoulsFormats.BND4]::Read($request.outputBinder)
Need ((Hash ([IO.File]::ReadAllBytes($request.outputBinder)))-eq(Hash $bytes)) 'Disk output differs'
Need ((Hash ([IO.File]::ReadAllBytes($request.sourceBinder)))-eq$request.expectedSourceSha256) 'Source Binder changed'
$report=@{schema='EldenNR.NativeAnimationAppendReport.v1';status='PASS';source=$request.sourceBinder;sourceSha256=$request.expectedSourceSha256;output=$request.outputBinder;outputSha256=Hash $bytes;member=$request.memberName;added=$added;originalAnimationCount=$originalIds.Count;allOriginalAnimationsPreserved=$true;nativeSourceEventGroupsPreserved=$true;explicitEventFieldEditsVerified=$true;unselectedBinderMembersPreserved=$true;diskReadback=$true;gameplayVerified=$false}
[void][IO.Directory]::CreateDirectory((Split-Path ([IO.Path]::GetFullPath($ReportPath))))
[IO.File]::WriteAllText($ReportPath,($report|ConvertTo-Json -Depth 12),[Text.UTF8Encoding]::new($false))
Write-Output "NATIVE_ANIMATION_APPEND_PASS added=$($added.Count)"
