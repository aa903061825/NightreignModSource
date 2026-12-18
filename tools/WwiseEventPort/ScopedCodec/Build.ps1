param([Parameter(Mandatory=$true)][string]$OutputRoot)
$ErrorActionPreference='Stop'
$out=[IO.Path]::GetFullPath($OutputRoot)
if(Test-Path -LiteralPath $out){throw 'Build output must be a new directory.'}
$cargo=(Get-Command cargo -ErrorAction Stop).Source
if(!(Test-Path -LiteralPath $cargo)){throw 'An existing local Cargo installation is required.'}
$env:CARGO_NET_OFFLINE='true'
& $cargo build --offline --locked --release --manifest-path (Join-Path $PSScriptRoot 'Cargo.toml') --target-dir $out
if($LASTEXITCODE-ne0){throw 'Offline scoped-codec build failed.'}
$exe=Join-Path $out 'release\eldennr-rewwise-music-recovery.exe'
if(!(Test-Path -LiteralPath $exe)){throw 'Scoped-codec executable was not produced.'}
Get-FileHash -LiteralPath $exe -Algorithm SHA256
