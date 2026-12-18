# Header fields of every <dir>/*.tae -> <dir>/headers.json (assemble's DECLARED_PRIVATE_NEW_TAE header).
param([string]$Dir)
$ErrorActionPreference='Stop'
[Console]::OutputEncoding=[System.Text.UTF8Encoding]::new($false)
Add-Type -Path "$PSScriptRoot/../../../tools/TaeMergeTool/bin/Release/net8.0/SoulsFormats.dll" 
$out=@{}
Get-ChildItem -LiteralPath $Dir -Filter '*.tae'|ForEach-Object {
 $t=[SoulsFormats.TAE]::Read($_.FullName)
 $out[$_.BaseName]=@{Format=$t.Format.ToString();IsOldDemonsSoulsFormat_0x1000A=$t.IsOldDemonsSoulsFormat_0x1000A;IsOldDemonsSoulsFormat_0x10000=$t.IsOldDemonsSoulsFormat_0x10000;AnimCount2Value=$t.AnimCount2Value;BigEndian=$t.BigEndian;ID=$t.ID;Flags=[Convert]::ToHexString($t.Flags);SkeletonName=$t.SkeletonName;SibName=$t.SibName;EventBank=$t.EventBank}
}
$out|ConvertTo-Json -Depth 8|Set-Content -Encoding utf8 "$Dir/headers.json"
