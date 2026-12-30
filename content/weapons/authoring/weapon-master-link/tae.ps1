param([Parameter(Mandatory)][string]$SourcePath, [switch]$Apply)
$ErrorActionPreference='Stop'
$lib=Join-Path $PSScriptRoot '../../../../tools/TaeEventDump/bin/Release/net8.0'
[void][Runtime.InteropServices.NativeLibrary]::Load("$lib\oo2core_9_win64.dll")
Add-Type -Path "$lib\SoulsFormats.dll"
$src=(Resolve-Path -LiteralPath $SourcePath).Path
[void][IO.Directory]::CreateDirectory("$PSScriptRoot/out")
$bank=[SoulsFormats.BND4]::Read($src)
Add-Type -CompilerOptions "/nowarn:1701,1702" -ReferencedAssemblies "$lib\SoulsFormats.dll","System.Collections","System.Linq","System.Console","System.Runtime" -TypeDefinition (Get-Content "$PSScriptRoot/tae.cs" -Raw)
if($Apply){
 [Mix]::Edit($bank,"$PSScriptRoot/plan.tsv")
 $dest="$PSScriptRoot/out/c0000.anibnd.dcx"
 $bank.Write($dest)
 [Mix]::Check([SoulsFormats.BND4]::Read($src),[SoulsFormats.BND4]::Read($dest))
}else{[Mix]::Dump($bank,"$PSScriptRoot/out/moves.tsv")}

