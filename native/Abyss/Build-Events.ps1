[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$WorkRoot,
    [string]$SoulsFormatsDll=$env:ABYSS_SOULSFORMATS,
    [string]$GameDir=$env:ABYSS_GAME,[ValidateSet('phase1','phase2')][string]$Phase='phase1')
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false)
$env:DOTNET_CLI_TELEMETRY_OPTOUT='1'
$env:DOTNET_SKIP_FIRST_TIME_EXPERIENCE='1'
$WorkRoot=[IO.Path]::GetFullPath($WorkRoot)
$SoulsFormatsDll=(Resolve-Path -LiteralPath $SoulsFormatsDll).Path
$t=Join-Path $PSScriptRoot 'tools\emevd_tool'
$out=Join-Path $WorkRoot 'event-tool'
New-Item -ItemType Directory $out -Force|Out-Null
& dotnet build "$t\emevd_tool.csproj" -c Release -o $out "-p:SoulsFormatsDll=$SoulsFormatsDll" -p:BaseIntermediateOutputPath="$WorkRoot\event-obj\" *> "$out\build.log"
if($LASTEXITCODE-ne0){Get-Content "$out\build.log" -Tail 45;throw 'Event tool build failed'}
Copy-Item (Join-Path $GameDir 'oo2core_9_win64.dll') $out -Force
Get-ChildItem (Split-Path $SoulsFormatsDll) -Filter '*.dll' | Where-Object { $_.Name -notin @('PortRead.dll','SoulsFormats.dll','oo2core_9_win64.dll') } | Copy-Item -Destination $out -Force
if($Phase-eq'phase2'){
 $config="$WorkRoot\event-config.json"
 $i=Get-Content $config -Raw -Encoding UTF8|ConvertFrom-Json
 if((Get-FileHash -LiteralPath $i.commonPath).Hash-ne$i.commonSha256){throw 'Phase1 common identity changed'}
}else{
 $i=Get-Content "$WorkRoot\effective-inputs.json" -Raw|ConvertFrom-Json
 $config="$WorkRoot\flag-allocation.json"
}
& "$out\emevd_tool.exe" "abyss-$Phase" $i.commonPath "$WorkRoot\delta\event\common.emevd.dcx" $config "$WorkRoot\event-merge.json" *> "$out\merge.log"
if($LASTEXITCODE-ne0){Get-Content "$out\merge.log" -Tail 35;throw 'Event semantic merge failed'}
Get-Content "$out\merge.log"
[ordered]@{status='PASS';phase=$Phase;phase2Source=(Get-FileHash "$t\AbyssPhase2.cs").Hash;time=(Get-Date).ToString('o');source=(Get-FileHash "$t\Abyss.cs").Hash;verifier=(Get-FileHash "$t\Program.cs").Hash;soulsFormats=(Get-FileHash "$out\SoulsFormats.dll").Hash;binary=(Get-FileHash "$out\emevd_tool.dll").Hash;networkUsed=$false;gameLaunched=$false}|ConvertTo-Json|Set-Content "$WorkRoot\event-build-provenance.json" -Encoding utf8
