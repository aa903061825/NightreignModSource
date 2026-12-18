[CmdletBinding()]
param([Parameter(Mandatory)][string]$WorkRoot,[Parameter(Mandatory)][string]$InputRoot,[ValidateSet('Extract','Pack')][string]$Mode='Extract')
$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
$w=[IO.Path]::GetFullPath($WorkRoot)
$utf8=[Text.UTF8Encoding]::new($false)
function Hash($p){(Get-FileHash -LiteralPath $p).Hash.ToLowerInvariant()}
function BytesHash([byte[]]$b){[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($b)).ToLowerInvariant()}
function Save($p,$v){[IO.Directory]::CreateDirectory((Split-Path $p))|Out-Null;[IO.File]::WriteAllText($p,($v|ConvertTo-Json -Depth 30)+"`n",$utf8)}
function Read($p){Get-Content -LiteralPath $p -Raw -Encoding UTF8|ConvertFrom-Json}
function TextureState($t){@{name=$t.Name;format=[int]$t.Format;flags1=[int]$t.Flags1;type=[int]$t.Type;mipmaps=[int]$t.Mipmaps;sha256=(BytesHash $t.Bytes)}}
function FileState($f){@{id=$f.ID;name=$f.Name;flags=[int]$f.Flags;sha256=(BytesHash $f.Bytes)}}
# Load the already-installed local codec by absolute path before SoulsFormats.
[void][Runtime.InteropServices.NativeLibrary]::Load((Join-Path $env:ABYSS_GAME 'oo2core_9_win64.dll'))
Add-Type -Path $env:ABYSS_SOULSFORMATS
$inputs=@();$output=@()
if($Mode-eq'Pack'){$manifest=Read "$w/native-rank-asset-inputs.json";$pixels=Read "$w/numeral-assets/pixel-validation.json";if($pixels.status-ne'PASS'-or-not$pixels.onlyNumeralRegionChanged){throw 'Numeral-only pixel readback missing'}}
foreach($quality in @('h','l')){
 $paths=@{};foreach($ext in @('tpf','sblytbnd')){
  $rel="menu/01_common_$quality.$ext.dcx";$found=$null
  $p=Join-Path $InputRoot $rel;if(Test-Path -LiteralPath $p -PathType Leaf){$found=$p}
  if(-not$found){throw "Effective source missing $rel"};$paths[$ext]=$found
 }
 $b=[SoulsFormats.BND4]::Read($paths.sblytbnd);$tpf=[SoulsFormats.TPF]::Read($paths.tpf)
 $oldFiles=@($b.Files|ForEach-Object {FileState $_});$oldTextures=@($tpf.Textures|ForEach-Object {TextureState $_})
 $binding=$null
 foreach($f in $b.Files){
  if($f.Name-notlike'*.layout'){continue};[xml]$xml=$utf8.GetString($f.Bytes).TrimStart([char]0xFEFF)
  foreach($node in $xml.TextureAtlas.SubTexture){
   if($node.name-match'^MENU_MenuIcon_(780009[0-8])\.png$'){throw 'Private numeral image namespace collision'}
   if($node.name-eq'MENU_MenuIcon_40207.png'){
    if($binding){throw 'Ambiguous native rank5 image'}
    $atlas=[IO.Path]::GetFileNameWithoutExtension($f.Name);$textures=@($tpf.Textures|Where-Object Name -ceq $atlas)
    if($textures.Count-ne1){throw "Native atlas missing $atlas"}
    $binding=@{atlas=$atlas;x=[int]$node.x;y=[int]$node.y;width=[int]$node.width;height=[int]$node.height;originalWidth=[int]$node.originalWidth;originalHeight=[int]$node.originalHeight;half=[int]$node.half;layoutName=$f.Name}
    if($Mode-eq'Extract'){
     [IO.Directory]::CreateDirectory("$w/numeral-assets")|Out-Null
     [IO.File]::WriteAllBytes("$w/numeral-assets/source-$quality.dds",$textures[0].Bytes)
     [IO.File]::WriteAllBytes("$w/numeral-assets/source-$quality.layout",$f.Bytes)
    }
   }
  }
 }
 if(-not$binding){throw "Native rank5 unavailable for $quality"}
 $record=@{quality=$quality;tpfSource=$paths.tpf;tpfSha256=(Hash $paths.tpf);layoutSource=$paths.sblytbnd;layoutSha256=(Hash $paths.sblytbnd);binding=$binding;originalTextures=$oldTextures;originalLayouts=$oldFiles}
 if($Mode-eq'Extract'){$inputs+=$record;continue}
 $pinned=@($manifest.qualities|Where-Object quality -eq $quality);if($pinned.Count-ne1-or$pinned[0].tpfSha256-cne$record.tpfSha256-or$pinned[0].layoutSha256-cne$record.layoutSha256){throw 'Effective UI source changed since extraction'}
 $name="SB_AbyssRankNumerals_v11r5_$quality";$dds="$w/numeral-assets/$name.dds";$layout="$w/numeral-assets/$name.layout"
 $check=@($pixels.qualities|Where-Object quality -eq $quality);if($check.Count-ne1-or$check[0].ddsSha256-cne(Hash $dds)-or$check[0].layoutSha256-cne(Hash $layout)){throw 'Generated numeral assets changed'}
 if(@($tpf.Textures|Where-Object Name -ceq $name).Count){throw 'Private texture collision'}
 $new=[SoulsFormats.TPF+Texture]::new($name,[byte]102,[byte]0,[IO.File]::ReadAllBytes($dds),$tpf.Platform);$tpf.Textures.Add($new)
 $id=($b.Files|Measure-Object -Property ID -Maximum).Maximum+1
 $newFile=[SoulsFormats.BinderFile]::new([SoulsFormats.Binder+FileFlags]::Flag1,[int]$id,($binding.layoutName -replace '[^\\/]+$',"$name.layout"),[IO.File]::ReadAllBytes($layout));$b.Files.Add($newFile)
 $out="$w/native-rank-overlay/menu";[IO.Directory]::CreateDirectory($out)|Out-Null
 $tp="$out/01_common_$quality.tpf.dcx";$bp="$out/01_common_$quality.sblytbnd.dcx"
 $tpf.Write($tp);$b.Write($bp)
 $rt=[SoulsFormats.TPF]::Read($tp);$rb=[SoulsFormats.BND4]::Read($bp)
 if($rt.Textures.Count-ne$oldTextures.Count+1-or$rb.Files.Count-ne$oldFiles.Count+1){throw 'Output member count mismatch'}
 for($i=0;$i-lt$oldTextures.Count;$i++){if((TextureState $rt.Textures[$i]|ConvertTo-Json -Compress)-cne($oldTextures[$i]|ConvertTo-Json -Compress)){throw "Existing texture altered $quality $i"}}
 for($i=0;$i-lt$oldFiles.Count;$i++){if((FileState $rb.Files[$i]|ConvertTo-Json -Compress)-cne($oldFiles[$i]|ConvertTo-Json -Compress)){throw "Existing layout altered $quality $i"}}
 if((BytesHash $rt.Textures[$rt.Textures.Count-1].Bytes)-cne(Hash $dds)-or(BytesHash $rb.Files[$rb.Files.Count-1].Bytes)-cne(Hash $layout)){throw 'New member readback differs'}
 $output+=@{physicalPath="menu/01_common_$quality.tpf.dcx";output=$tp;outputSha256=(Hash $tp);sourcePath=$paths.tpf;sourceSha256=$record.tpfSha256;preservedMembers=$oldTextures.Count;addedMember=$name}
 $output+=@{physicalPath="menu/01_common_$quality.sblytbnd.dcx";output=$bp;outputSha256=(Hash $bp);sourcePath=$paths.sblytbnd;sourceSha256=$record.layoutSha256;preservedMembers=$oldFiles.Count;addedMember="$name.layout"}
 Write-Output "NATIVE_NUMERAL_MERGE_PASS quality=$quality preservedTextures=$($oldTextures.Count) preservedLayouts=$($oldFiles.Count)"
}
if($Mode-eq'Extract'){Save "$w/native-rank-asset-inputs.json" @{status='PASS';qualities=$inputs;sourceResolution='local menu folder';gameLaunched=$false};'NATIVE_RANK_INPUTS_READY'}
else{Save "$w/native-rank-assets.json" @{status='PASS';files=$output;originalMembersByteIdentical=$true;onlyNumeralRegionChanged=$true;nativeDepth=5;imageIds=@(7800090..7800098);qualities=@('h','l');pixelEvidence="$w/numeral-assets/pixel-validation.json";gameLaunched=$false;visualGameAcceptance=$false};'NATIVE_RANK_ASSETS_READY'}
