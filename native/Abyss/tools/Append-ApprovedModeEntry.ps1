[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$EntryImage,
    [string]$SourcePak='',
    [string]$OutputRoot=''
)
$ErrorActionPreference='Stop'
if(-not $SourcePak){$SourcePak=Join-Path $PSScriptRoot '../assets/abyss_ui.pak'}
if(-not $OutputRoot){$OutputRoot=Join-Path $PSScriptRoot '../build/runtime-assets'}
Add-Type -AssemblyName System.Drawing
$source=(Resolve-Path -LiteralPath $SourcePak).Path
$png=(Resolve-Path -LiteralPath $EntryImage).Path
if(-not(Test-Path -LiteralPath $png -PathType Leaf)){throw 'Approved mode-entry PNG missing'}
$bytes=[IO.File]::ReadAllBytes($source)
if([Text.Encoding]::ASCII.GetString($bytes,0,4) -ne 'AWPK'){throw 'Invalid source archive'}
$count=[BitConverter]::ToInt32($bytes,8)
$header=12+60*$count
if($header -gt $bytes.Length){throw 'Truncated source archive'}
for($i=0;$i -lt $count;$i++){
    $name=[Text.Encoding]::ASCII.GetString($bytes,12+60*$i,48).Trim([char]0)
    if($name -eq 'ETERNAL_MODE_ENTRY'){throw 'Mode entry already present'}
}
$bitmap=[Drawing.Bitmap]::new($png)
try {
    if($bitmap.Width -ne 457 -or $bitmap.Height -ne 68){throw 'Approved mode-entry dimensions changed'}
    $rgba=[byte[]]::new($bitmap.Width*$bitmap.Height*4)
    for($y=0;$y -lt $bitmap.Height;$y++){
        for($x=0;$x -lt $bitmap.Width;$x++){
            $c=$bitmap.GetPixel($x,$y);$j=($y*$bitmap.Width+$x)*4
            $rgba[$j]=$c.R;$rgba[$j+1]=$c.G;$rgba[$j+2]=$c.B;$rgba[$j+3]=$c.A
        }
    }
} finally {$bitmap.Dispose()}
New-Item -ItemType Directory -Path $OutputRoot -Force|Out-Null
$dest=Join-Path $OutputRoot 'abyss_ui.pak'
if ([IO.Path]::GetFullPath($dest) -eq $source) {throw 'Use separate input and output directories'}
$stream=[IO.File]::Open($dest,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write)
$writer=[IO.BinaryWriter]::new($stream)
try {
    $writer.Write($bytes,0,8)
    $writer.Write([int]($count+1))
    # Every existing pixel offset shifts by one 60-byte table record.
    for($i=0;$i -lt $count;$i++){
        $at=12+60*$i
        $writer.Write($bytes,$at,56)
        $writer.Write([int]([BitConverter]::ToInt32($bytes,$at+56)+60))
    }
    $nameBytes=[byte[]]::new(48)
    [Text.Encoding]::ASCII.GetBytes('ETERNAL_MODE_ENTRY').CopyTo($nameBytes,0)
    $writer.Write($nameBytes)
    $writer.Write([int]457);$writer.Write([int]68)
    $writer.Write([int]($bytes.Length+60))
    $writer.Write($bytes,$header,$bytes.Length-$header)
    $writer.Write($rgba)
} finally {$writer.Dispose()}
$fontOutput=Join-Path $OutputRoot 'fonts'
New-Item -ItemType Directory -Path $fontOutput -Force|Out-Null
Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot '../assets/fonts') -File |
    ForEach-Object {Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $fontOutput $_.Name) -Force}
function HashBytes([byte[]]$data){
    $sha=[Security.Cryptography.SHA256]::Create()
    try {return ([BitConverter]::ToString($sha.ComputeHash($data))).Replace('-','').ToLowerInvariant()}
    finally {$sha.Dispose()}
}
$result=[ordered]@{
    status='PASS';sourcePak=$source;sourceSha256=(HashBytes $bytes)
    approvedPng=$png;approvedSha256=(HashBytes ([IO.File]::ReadAllBytes($png)))
    outputPak=$dest;outputSha256=(HashBytes ([IO.File]::ReadAllBytes($dest)))
    entryRgbaSha256=(HashBytes $rgba)
    spriteCount=$count+1;dimensions='457x68'
}
$result|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $OutputRoot 'mode-entry-validation.json') -Encoding UTF8
$result|ConvertTo-Json -Compress
