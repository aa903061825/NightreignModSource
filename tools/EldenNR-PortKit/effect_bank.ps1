param([Parameter(Mandatory)][string]$Request,[Parameter(Mandatory)][string]$Output)
$ErrorActionPreference='Stop'
$c=Get-Content -LiteralPath $Request -Raw -Encoding utf8|ConvertFrom-Json
[Reflection.Assembly]::LoadFrom((Join-Path $c.project 'tools/BinderMergeTool/bin/Release/net8.0/SoulsFormats.dll'))|Out-Null
$oodle=Join-Path $c.project 'tools/WitchyBND-3.0.1.0/oo2core_9_win64.dll'
[void][Runtime.InteropServices.NativeLibrary]::Load($oodle)
[IO.Directory]::CreateDirectory($c.directory)|Out-Null
$ids=[Collections.Generic.HashSet[int]]::new()
foreach($i in $c.ids){[void]$ids.Add([int]$i)}
# Changed TAE members first: their absolute sound events and spawned FFX ids join the lookup.
$taeSounds=@()
$taeEffects=@()
$taeSpEffects=@()
$taeAnimations=@()
$taeUnchangedAnimations=@()
# A partial port rewrites a whole TAE member. Compare complete action semantics,
# not merely member bytes, before attributing unchanged native dependencies to it.
# Reuse the production merge owner's full group-layout fingerprint (no ID allowlist).
$utf8=[Text.UTF8Encoding]::new($false)
. (Join-Path $c.project 'tools/EldenNR-ComponentReplay/owner_common.ps1')
. (Join-Path $c.project 'tools/EldenNR-ComponentReplay/owner_tae.ps1')
if($c.tae -and $c.tae -ne $c.baseTae){
 $old=@{}
 if($c.baseTae){foreach($f in [SoulsFormats.BND4]::Read($c.baseTae).Files){if($f.Name -match '\.tae$'){$old[$f.Name]=$f.Bytes}}}
 foreach($file in [SoulsFormats.BND4]::Read($c.tae).Files){
  if($file.Name -notmatch '\.tae$'){continue}
  if($old.ContainsKey($file.Name) -and [Linq.Enumerable]::SequenceEqual[byte]([byte[]]$old[$file.Name],[byte[]]$file.Bytes)){continue}
  $tae=[SoulsFormats.TAE]::Read($file.Bytes)
  if($tae.BigEndian){continue}
  $taeAnimations+=@{file=[IO.Path]::GetFileName($file.Name);ids=@($tae.Animations|ForEach-Object {[long]$_.ID})}
  $oldActions=@{}
  $repeatedActions=@{}
  $oldTae=$null
  if($old.ContainsKey($file.Name)){
   $oldTae=[SoulsFormats.TAE]::Read([byte[]]$old[$file.Name])
   if((Json (Private-TaeHeader $oldTae)) -ceq (Json (Private-TaeHeader $tae))){
    foreach($prior in $oldTae.Animations){
     $key=[long]$prior.ID
     $hash=Action-Hash $oldTae $prior 'FULL_EVENT_GROUP_LAYOUT_V2'
     if($oldActions.ContainsKey($key)){
      if(-not $repeatedActions.ContainsKey($key)){$repeatedActions[$key]=@($oldActions[$key])}
      $repeatedActions[$key]+=$hash
     }else{$oldActions[$key]=$hash}
    }
   }
  }
  # A shared member can contain a real action and an import stub with the same id.
  # Only reuse such a group if every occurrence survives in the same order.
  foreach($key in $repeatedActions.Keys){
   $actual=@(foreach($item in $tae.Animations){if($item.ID -eq $key){Action-Hash $tae $item 'FULL_EVENT_GROUP_LAYOUT_V2'}})
   if(($actual -join ',') -cne ($repeatedActions[$key] -join ',')){throw "Ambiguous baseline TAE action changed: $($file.Name):$key"}
  }
  foreach($a in $tae.Animations){
   $owner=[IO.Path]::GetFileName($file.Name)+':'+$a.ID
   if($repeatedActions.ContainsKey([long]$a.ID)){
    $taeUnchangedAnimations+=@{owner=$owner;fingerprint=(Action-Hash $tae $a 'FULL_EVENT_GROUP_LAYOUT_V2')}
    continue
   }
   if($oldActions.ContainsKey([long]$a.ID) -and
      $oldActions[[long]$a.ID] -ceq (Action-Hash $tae $a 'FULL_EVENT_GROUP_LAYOUT_V2')){
    $taeUnchangedAnimations+=@{owner=$owner;fingerprint=$oldActions[[long]$a.ID]}
    continue
   }
   foreach($e in $a.Events){
    if($e.Type -eq 129){
     $p=$e.GetParameterBytes($false)
     if($p.Length -lt 32 -or [BitConverter]::ToInt32($p,0) -ne 5){continue}
     $id=[BitConverter]::ToInt32($p,4)
     # Category 5 is an absolute s-event; offset kinds are engine-dependent.
     if($id -gt 0 -and $p[28] -eq 255){$taeSounds+=@{soundId=$id;owner=$owner}}
    }elseif($e.Type -eq 95 -or $e.Type -eq 96 -or $e.Type -eq 118){
     # 118 SpawnFFX_Blade (swing light) also names an FXR file in its first int
     $p=$e.GetParameterBytes($false)
     if($p.Length -lt 4){continue}
     $id=[BitConverter]::ToInt32($p,0)
     # Small ids (400/410/420 ...) are weapon-relative slots resolved at run time, not FXR files.
     # 118 also keeps its blade tip (s16 at 8; -1 = none) and slot (s16 at 10) for the blade-tip / blade-slot checks
     $tip=if($e.Type -eq 118 -and $p.Length -ge 10){[int][BitConverter]::ToInt16($p,8)}else{$null}
     $slot=if($e.Type -eq 118 -and $p.Length -ge 12){[int][BitConverter]::ToInt16($p,10)}else{$null}
     if($id -ge 10000){$taeEffects+=@{fxrId=$id;owner=$owner;type=[int]$e.Type;tip=$tip;slot=$slot};[void]$ids.Add($id)}
    }elseif($e.Type -eq 66 -or $e.Type -eq 67 -or $e.Type -eq 302 -or $e.Type -eq 331){
     # SpEffect events: one id at 0; 331 AddSpEffect_WeaponArts has a second (not enough FP) at 4
     $p=$e.GetParameterBytes($false)
     foreach($o in @(0,4)){
      if($o -eq 4 -and $e.Type -ne 331){continue}
      if($p.Length -lt $o+4){continue}
      $id=[BitConverter]::ToInt32($p,$o)
      if($id -gt 0){$taeSpEffects+=@{spEffectId=$id;owner=$owner;type=[int]$e.Type}}
     }
    }
   }
  }
 }
}
$found=@{}
$lists=@{}
foreach($bank in $c.banks){
 $bnd=[SoulsFormats.BND4]::Read($bank)
 foreach($file in $bnd.Files){
  if($file.Name -match 'f(\d+)\.fxr$'){
   $id=[int]$Matches[1]
   if($ids.Contains($id) -and $found.ContainsKey([string]$id)){
    # Same ID in a later resident bank: first-registered wins (ce -> dlc01 -> c0000), so a differing copy makes the effective file depend on load order.
    if(-not [Linq.Enumerable]::SequenceEqual([byte[]]$file.Bytes,[byte[]][IO.File]::ReadAllBytes($found[[string]$id].path))){$found[[string]$id].shadows+=@($bank);$found[[string]$id].shadowSha256+=@([Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([byte[]]$file.Bytes)))}
   }elseif($ids.Contains($id)){
    $path=Join-Path $c.directory ('f'+$id.ToString('000000000')+'.fxr')
    [IO.File]::WriteAllBytes($path,$file.Bytes)
    # Header byte 4: 1 in every vanilla NR FXR, 0 in raw ER files that NR decodes with its own layout.
    $found[[string]$id]=@{bank=$bank;member=$file.Name;path=$path;nrHeader=[int]$file.Bytes[4];shadows=@();shadowSha256=@()}
   }
  }elseif($file.Name -match 'f(\d+)\.ffxreslist$'){
   $id=[int]$Matches[1]
   if($ids.Contains($id) -and -not $lists.ContainsKey([string]$id)){
    $lists[[string]$id]=@([Text.Encoding]::UTF8.GetString($file.Bytes) -split "[`0`r`n]+" | Where-Object {$_ -and $_ -notmatch '\.(tif|dds)$'})
   }
  }
 }
 $bnd=$null
}
foreach($k in @($found.Keys)){$found[$k].models=@($lists[$k] | Where-Object {$_})}
ConvertTo-Json -InputObject @{effects=$found;taeSounds=$taeSounds;taeEffects=$taeEffects;taeSpEffects=$taeSpEffects;taeAnimations=$taeAnimations;taeUnchangedAnimations=$taeUnchangedAnimations} -Depth 8|Set-Content -LiteralPath $Output -Encoding utf8
