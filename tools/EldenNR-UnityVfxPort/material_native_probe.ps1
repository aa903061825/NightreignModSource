param(
 [Parameter(Mandatory)][string]$MatbinDirectory,
 [Parameter(Mandatory)][string]$Shaders,
 [Parameter(Mandatory)][string]$Output,
 [string]$SoulsFormats = (Join-Path $PSScriptRoot '../FlverMergeTool/bin/Release/net8.0/SoulsFormats.dll'),
 [string]$Oodle = (Join-Path $PSScriptRoot '../BinderMergeTool/bin/Release/net8.0/oo2core_9_win64.dll')
)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
if(Test-Path -LiteralPath $Output){throw 'Fresh native probe output required'}
[Reflection.Assembly]::LoadFrom([IO.Path]::GetFullPath($SoulsFormats))|Out-Null
[Runtime.InteropServices.NativeLibrary]::Load([IO.Path]::GetFullPath($Oodle))|Out-Null
function HashBytes([byte[]]$b){[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($b)).ToLowerInvariant()}
function Save($path,$data){[IO.File]::WriteAllText($path,($data|ConvertTo-Json -Depth 30),[Text.UTF8Encoding]::new($false))}
$libraryBytes=[IO.File]::ReadAllBytes($Shaders)
$library=[SoulsFormats.BND4]::Read($libraryBytes)
$materials=@()
$families=@{}
foreach($f in Get-ChildItem -LiteralPath $MatbinDirectory -File -Filter '*.matbin'){
 $bytes=[IO.File]::ReadAllBytes($f.FullName)
 $m=[SoulsFormats.MATBIN]::Read($bytes)
 $family=[IO.Path]::GetFileNameWithoutExtension($m.ShaderPath)
 $matches=@($library.Files | Where-Object {[IO.Path]::GetFileName($_.Name) -ceq ($family+'.shaderbdle')})
 if($matches.Count -gt 1){throw "Ambiguous native shader family: $family"}
 $materials+=@{path=$f.FullName;sha256=(HashBytes $bytes);material=$m;family=$family;canonicalSha256=(HashBytes $m.Write());shaderBundleResolved=($matches.Count -eq 1)}
 if($matches.Count -eq 1){$families[$family]=$matches[0]}
}
New-Item -ItemType Directory -Path $Output|Out-Null
$bundles=@()
foreach($family in $families.Keys){
 $f=$families[$family]
 $dir=Join-Path $Output $family
 New-Item -ItemType Directory -Path $dir|Out-Null
 $outer=Join-Path $Output ($family+'.shaderbdle')
 [IO.File]::WriteAllBytes($outer,$f.Bytes)
 $b=[SoulsFormats.BND4]::Read($f.Bytes)
 $rows=@()
 foreach($p in $b.Files){
  $dst=Join-Path $dir ([IO.Path]::GetFileName($p.Name))
  [IO.File]::WriteAllBytes($dst,$p.Bytes)
  $rows+=@{name=$p.Name;id=$p.ID;path=$dst;sha256=(HashBytes $p.Bytes);length=$p.Bytes.Length}
 }
 $read=[SoulsFormats.BND4]::Read([IO.File]::ReadAllBytes($outer))
 if($read.Files.Count -ne $b.Files.Count){throw 'Native shader extraction readback count differs'}
 for($i=0;$i -lt $b.Files.Count;$i++){
  if($read.Files[$i].Name -cne $b.Files[$i].Name -or (HashBytes $read.Files[$i].Bytes) -cne (HashBytes $b.Files[$i].Bytes)){throw 'Native shader extraction readback bytes differ'}
 }
 $bundles+=@{family=$family;sourceMember=$f.Name;sourceStorageId=$f.ID;sha256=(HashBytes $f.Bytes);members=$rows}
}
Save (Join-Path $Output 'native-contracts.json') @{schema='EldenNR.UnityVfx.NativeProbe.v1';shaders=@{path=$Shaders;sha256=(HashBytes $libraryBytes)};materials=$materials;bundles=$bundles;nativeBytesPreserved=$true;gameplay=$false}
Write-Output "NativeVfxProbe|Materials=$($materials.Count)|Families=$($bundles.Count)"
