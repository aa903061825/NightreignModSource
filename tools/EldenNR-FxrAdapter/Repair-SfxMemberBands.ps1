[CmdletBinding()]
param([Parameter(Mandatory)][string]$Config)
$ErrorActionPreference='Stop'
$c=Get-Content -LiteralPath $Config -Raw -Encoding utf8|ConvertFrom-Json
Add-Type -Path $c.libraryPath
[void][Runtime.InteropServices.NativeLibrary]::Load($c.oodlePath)
function Hash($b){[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([byte[]]$b)).ToLowerInvariant()}
function Leaf($s){$s.Replace('/','\').Split('\')[-1]}
if(Test-Path -LiteralPath $c.output){throw 'Output exists'}
if((Get-FileHash -LiteralPath $c.input).Hash.ToLowerInvariant()-cne$c.inputSha256){throw 'Input hash differs'}
$b=[SoulsFormats.BND4]::Read($c.input);$before=@{};$used=@{}
foreach($m in $b.Files){if($before.ContainsKey($m.Name)){throw 'Ambiguous member name'};$before[$m.Name]=@{id=$m.ID;hash=(Hash $m.Bytes);flags=$m.Flags};$used[$m.ID]=$true}
$selected=@{};$changes=@();$fxrIds=@{}
$byLeaf=@{};foreach($m in $b.Files){$leaf=Leaf $m.Name;if(-not$byLeaf.ContainsKey($leaf)){$byLeaf[$leaf]=[Collections.Generic.List[object]]::new()};$byLeaf[$leaf].Add($m)}
$repairPairs=$c.PSObject.Properties['repairUnpairedResources']-and$c.repairUnpairedResources-eq$true
$pairRepairs=@{}
if($repairPairs){
 foreach($e in $c.entries){
  if(-not$e.name.EndsWith('.fxr')){continue}
  $fx=@($byLeaf[$e.name])
  $rlName=[IO.Path]::ChangeExtension($e.name,'.ffxreslist')
  $rl=@($byLeaf[$rlName])
  if($fx.Count-ne1-or$rl.Count-ne1){throw 'Pair repair requires one exact FXR and resource list'}
  if(@($c.entries|Where-Object name -ceq $rlName).Count-ne1){throw 'Both members must be selected for pair repair'}
  if($rl[0].ID-ne$fx[0].ID+400000){$pairRepairs[$e.name]=$true;$pairRepairs[$rlName]=$true}
 }
}
foreach($e in $c.entries){
 if($selected.ContainsKey($e.name)){throw 'Duplicate selection'};$selected[$e.name]=$true
 $matches=@($byLeaf[$e.name])
 if($matches.Count-ne1){throw "Ambiguous or absent member $($e.name)"};$m=$matches[0]
 if($null-eq$m-or(Leaf $m.Name)-cne$e.name){throw 'Selected member name differs'}
 if($m.ID-ne$e.expectedId-or(Hash $m.Bytes)-cne$e.expectedSha256){throw 'Member preimage differs'}
 $band=switch([IO.Path]::GetExtension($m.Name).ToLowerInvariant()){'.fxr'{@(0,99999)}'.tpf'{@(100000,199999)}'.flver'{@(200000,299999)}'.anibnd'{@(300000,399999)}'.ffxreslist'{@(400000,499999)}default{throw 'Unsupported SFX member type'}}
 if($m.ID-ge$band[0]-and$m.ID-le$band[1]-and-not$pairRepairs.ContainsKey($e.name)){throw 'Selected member is already in the proper band and not an explicitly selected broken pair'}
 $id=[int](($b.Files|Where-Object{$_.ID-ge$band[0]-and$_.ID-le$band[1]}|Measure-Object ID -Maximum).Maximum)+1
 if($id-lt$band[0]){$id=$band[0]}
 $stem=[IO.Path]::GetFileNameWithoutExtension($e.name)
 if($e.name.EndsWith('.ffxreslist')-and$fxrIds.ContainsKey($stem)){$id=400000+$fxrIds[$stem];if($used.ContainsKey($id)){throw 'Paired resource ID occupied'}}
 else{while($used.ContainsKey($id)-or($e.name.EndsWith('.fxr')-and$used.ContainsKey(400000+$id))){$id++}}
 if($id-gt$band[1]){throw 'ID band exhausted'};$used[$id]=$true
 if($e.name.EndsWith('.fxr')){$fxrIds[$stem]=$id}
 $changes+=@{name=$e.name;oldId=$m.ID;newId=$id;sha256=(Hash $m.Bytes)};$m.ID=$id
}
if(!$changes.Count){throw 'No selected repairs'}
$ordered=@($b.Files|Sort-Object ID);$b.Files.Clear();foreach($m in $ordered){$b.Files.Add($m)}
New-Item -ItemType Directory (Split-Path $c.output) -Force|Out-Null
$b.Write($c.output)
$check=[SoulsFormats.BND4]::Read($c.output);if($check.Files.Count-ne$before.Count){throw 'Membership changed'}
$byLeaf=@{};foreach($e in $changes){$byLeaf[$e.name]=$e.newId};$last=-1
foreach($m in $check.Files){
 $old=$before[$m.Name];if($null-eq$old-or(Hash $m.Bytes)-cne$old.hash-or$m.Flags-ne$old.flags){throw 'Member content or metadata changed'}
 $expected=$old.id;if($byLeaf.ContainsKey((Leaf $m.Name))){$expected=$byLeaf[(Leaf $m.Name)]}
 if($m.ID-ne$expected-or$m.ID-lt$last){throw 'Unexpected member ID/order'};$last=$m.ID
}
$checkByLeaf=@{};foreach($m in $check.Files){$leaf=Leaf $m.Name;if(-not$checkByLeaf.ContainsKey($leaf)){$checkByLeaf[$leaf]=[Collections.Generic.List[object]]::new()};$checkByLeaf[$leaf].Add($m)}
foreach($stem in $fxrIds.Keys){
 if(-not$pairRepairs.ContainsKey($stem+'.fxr')){continue}
 $fx=@($checkByLeaf[$stem+'.fxr'])
 $rl=@($checkByLeaf[$stem+'.ffxreslist'])
 if($fx.Count-ne1-or$rl.Count-ne1-or$rl[0].ID-ne$fx[0].ID+400000){throw 'Reopened FXR/resource pair is inconsistent'}
}
@{status='PASS';input=$c.input;output=$c.output;changes=$changes;allMemberBytesUnchanged=$true;unselectedIdsUnchanged=$true;gameplayVerified=$false}|ConvertTo-Json -Depth 10|Set-Content -LiteralPath $c.report -Encoding utf8
"SFX_MEMBER_BANDS_PASS $($changes.Count)"
