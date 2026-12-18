[CmdletBinding()]
param([switch]$Force)
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$config=Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'comparison-sources.json') | ConvertFrom-Json
$out=Join-Path $root 'Catalogs/ERR/native-text'
$receipt=Join-Path $out 'source-archive.json'
$bhd=Join-Path $config.nativeRoot ($config.nativeTextArchive+'.bhd')
$bdt=Join-Path $config.nativeRoot ($config.nativeTextArchive+'.bdt')
$payload=Get-Item -LiteralPath $bdt
$identity=[ordered]@{archive=$bhd;headerSha256=(Get-FileHash -LiteralPath $bhd).Hash;payload=$bdt;payloadBytes=$payload.Length;payloadModifiedUtc=$payload.LastWriteTimeUtc.ToString('o');payloadIdentityKind='SIZE_AND_MTIME_WITH_TARGETED_MEMBER_EXTRACTION';gamePaths=@($config.nativeTextPaths)}
$key=$identity|ConvertTo-Json -Compress
if((Test-Path -LiteralPath $receipt) -and -not $Force){
    $old=Get-Content -Raw -LiteralPath $receipt|ConvertFrom-Json
    $present=$true
    foreach($path in $config.nativeTextPaths){if(-not (Test-Path -LiteralPath (Join-Path $out $path.TrimStart('/')))){$present=$false}}
    if($present -and $old.identityKey -eq $key){Write-Output 'Native text archive unchanged; reusing extracted members';return}
}
$pem=Join-Path $root ('tools/Nuxe-1.2.0/Nuxe 1.2.0/res/BinderKeys/EldenRingNightreign_PC/Key/'+$config.nativeTextArchive+'.pem')
& (Join-Path $root 'tools/SelectiveBhdExtract/bin/Release/net8.0/SelectiveBhdExtract.exe') $bhd $bdt $pem $out @($config.nativeTextPaths)
if($LASTEXITCODE -ne 0){throw 'Native text extraction failed'}
$files=@($config.nativeTextPaths|ForEach-Object{
    $file=Join-Path $out $_.TrimStart('/')
    [ordered]@{gamePath=$_;path=$file;sha256=(Get-FileHash -LiteralPath $file).Hash.ToLowerInvariant()}
})
[ordered]@{schemaVersion=1;identityKey=$key;source=$identity;files=$files;extractedAt=[DateTimeOffset]::Now.ToString('o')}|ConvertTo-Json -Depth 8|Set-Content -LiteralPath $receipt -Encoding utf8
