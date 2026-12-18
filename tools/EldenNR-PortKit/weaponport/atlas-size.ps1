# atlas-size.ps1 -Tpf <01_common .tpf.dcx> -Texture <name> : prints "<width> <height>" of that texture's DDS
# text.py writes them into a source layout whose TextureAtlas has none (ERTE PortKit item-icon-atlas)
param([Parameter(Mandatory=$true)][string]$Tpf,[Parameter(Mandatory=$true)][string]$Texture)
$ErrorActionPreference='Stop'
[Reflection.Assembly]::LoadFrom("$PSScriptRoot/../../../tools/BinderMergeTool/bin/Release/net8.0/SoulsFormats.dll" )|Out-Null
[void][Runtime.InteropServices.NativeLibrary]::Load("$PSScriptRoot/../../../tools/BinderMergeTool/bin/Release/net8.0/oo2core_9_win64.dll" )
$t=@([SoulsFormats.TPF]::Read($Tpf).Textures|Where-Object Name -ceq $Texture)
if($t.Count -ne 1){throw "Texture $Texture found $($t.Count) times"}
$b=$t[0].Bytes;"$([BitConverter]::ToInt32($b,16)) $([BitConverter]::ToInt32($b,12))"
