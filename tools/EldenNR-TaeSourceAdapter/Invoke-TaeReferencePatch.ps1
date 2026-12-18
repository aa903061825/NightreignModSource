[CmdletBinding()]
param([Parameter(Mandatory)][string]$RequestPath)
# Source-bound TAE reference edits; no timeline or action bodies are reconstructed.
$ErrorActionPreference='Stop';Set-StrictMode -Version Latest
$utf8=[Text.UTF8Encoding]::new($false);[Console]::OutputEncoding=$utf8
$q=Get-Content -LiteralPath $RequestPath -Raw -Encoding utf8|ConvertFrom-Json -Depth 100
function Need($ok,[string]$message){if(-not$ok){throw $message}}
function VariantHash([byte[]]$b){[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($b)).ToLowerInvariant()}
Need ($q.schemaVersion-eq1) 'Unsupported TAE reference schema'
Add-Type -Path ([string]$q.soulsFormatsAssembly)
$results=[Collections.Generic.List[object]]::new()
foreach($f in $q.files){
 Need (-not(Test-Path -LiteralPath $f.output)) "Existing output: $($f.output)"
 $raw=[IO.File]::ReadAllBytes([string]$f.input);Need ((VariantHash $raw)-ceq$f.inputSha256) 'TAE source changed'
 $t=[SoulsFormats.TAE]::Read($raw);Need (-not$t.BigEndian) 'Expected little-endian Nightreign TAE'
 $baseline=VariantHash $t.Write();$undo=[Collections.Generic.List[object]]::new();$selected=[Collections.Generic.HashSet[string]]::new()
 if($null-ne$f.header){Need ($t.ID-eq[int]$f.header.before-and[int]$f.header.after-ge0) 'Header preimage differs';$undo.Add(@{kind='header';before=$t.ID;after=[int]$f.header.after});$t.ID=[int]$f.header.after}
 foreach($op in $f.actions){
  $a=@($t.Animations|Where-Object ID -eq $op.id);Need ($a.Count-eq1) 'Missing/ambiguous action';$a=$a[0]
  foreach($edit in $op.fields){
   Need ($selected.Add("$($op.id)/$($edit.name)")) 'Repeated reference selector'
   $type=$a.MiniHeader.Type.ToString();$valid=($type-eq'Standard'-and$edit.name-in@('ImportsHKX','ImportHKXSourceAnimID'))-or($type-eq'ImportOtherAnim'-and$edit.name-eq'ImportFromAnimID')
   Need $valid 'Field is not an allowed reference on the actual miniheader type'
   Need ($a.MiniHeader.($edit.name)-eq$edit.before) 'Miniheader reference preimage differs'
   if($edit.name-eq'ImportsHKX'){Need ($edit.after-is[bool]) 'ImportsHKX must be a JSON boolean';$a.MiniHeader.($edit.name)=[bool]$edit.after}
   else{Need ($edit.after-ge0-and$edit.after-le[int]::MaxValue) 'Reference exceeds signed 32-bit domain';$a.MiniHeader.($edit.name)=[int]$edit.after}
   $undo.Add(@{kind='field';action=[long]$op.id;name=[string]$edit.name;before=$edit.before;after=$edit.after})
  }
  foreach($edit in $op.effects){
   Need ($selected.Add("$($op.id)/event/$($edit.index)")) 'Repeated event selector'
   Need ($edit.index-ge0-and$edit.index-lt$a.Events.Count) 'Invalid event index'
   $e=$a.Events[[int]$edit.index];$b=[byte[]]$e.GetParameterBytes($false)
   Need ($e.Type-eq67-and$b.Length-ge4-and(VariantHash $b)-ceq$edit.parameterSha256) 'Not the exact declared type67 SpEffect event'
   Need ([BitConverter]::ToInt32($b,0)-eq[int]$edit.before-and$edit.after-gt0-and$edit.after-le[int]::MaxValue) 'SpEffect reference preimage/target differs'
   $original=[byte[]]$b.Clone();[Array]::Copy([BitConverter]::GetBytes([int]$edit.after),0,$b,0,4);$e.SetParameterBytes($false,$b)
   $undo.Add(@{kind='effect';action=[long]$op.id;index=[int]$edit.index;before=$original;after=[int]$edit.after})
  }
 }
 Need ($undo.Count-gt0) 'No declared edits'
 $bytes=$t.Write();$check=[SoulsFormats.TAE]::Read($bytes)
 Need ((VariantHash $check.Write())-ceq(VariantHash $bytes)) 'TAE write/read serialization is not stable'
 foreach($op in $undo){
  if($op.kind-eq'header'){Need ($check.ID-eq$op.after) 'Header readback differs';$check.ID=$op.before;continue}
  $a=@($check.Animations|Where-Object ID -eq $op.action)[0]
  if($op.kind-eq'field'){Need ($a.MiniHeader.($op.name)-eq$op.after) 'Miniheader readback differs';$a.MiniHeader.($op.name)=$op.before}
  else{$e=$a.Events[$op.index];$b=$e.GetParameterBytes($false);Need ([BitConverter]::ToInt32($b,0)-eq$op.after) 'SpEffect readback differs';$e.SetParameterBytes($false,[byte[]]$op.before)}
 }
 Need ((VariantHash $check.Write())-ceq$baseline) 'Undeclared TAE metadata/action/event/group data changed'
 [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName([IO.Path]::GetFullPath([string]$f.output)))|Out-Null
 [IO.File]::WriteAllBytes([string]$f.output,$bytes)
 $fresh=[SoulsFormats.TAE]::Read([string]$f.output);Need ((VariantHash $fresh.Write())-ceq(VariantHash $bytes)) 'Disk readback differs'
 $results.Add(@{input=$f.input;output=$f.output;sha256=VariantHash $bytes;edits=$undo.Count;actions=$fresh.Animations.Count;unselectedDataPreserved=$true})
}
$result=@{status='PASS';schemaVersion=1;requestSha256=VariantHash ([IO.File]::ReadAllBytes($RequestPath));files=@($results);gameplayVerified=$false}
[IO.File]::WriteAllText([string]$q.reportPath,($result|ConvertTo-Json -Depth 12),$utf8)
$result|ConvertTo-Json -Depth 12 -Compress
