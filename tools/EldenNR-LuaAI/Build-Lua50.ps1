param([string]$VisualStudioPath)
$ErrorActionPreference='Stop'
if (-not $VisualStudioPath) {
 $where=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
 $VisualStudioPath=(& $where -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath).Trim()
}
$env:Path="$env:SystemRoot\System32;$env:SystemRoot;$env:SystemRoot\System32\WindowsPowerShell\v1.0"
& (Join-Path $VisualStudioPath 'Common7/tools/Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
$src=Join-Path $PSScriptRoot 'vendor/lua-5.0.3/src'
$inc=Join-Path $PSScriptRoot 'vendor/lua-5.0.3/include'
$out=Join-Path $PSScriptRoot 'bin'
New-Item -ItemType Directory -Path $out -Force | Out-Null
Push-Location $out
try {
 $core=@(Get-ChildItem -LiteralPath $src -Filter '*.c' | Where-Object Name -ne 'ltests.c' | ForEach-Object FullName)
 & cl.exe /nologo /O2 /MT /D_CRT_SECURE_NO_WARNINGS /DLUA_OPNAMES "/I$inc" "/I$src" $core (Join-Path $src 'lib/lauxlib.c') (Join-Path $src 'luac/luac.c') (Join-Path $src 'luac/print.c') /Fe:luac50.exe
 if ($LASTEXITCODE -ne 0) {throw 'Lua 5.0 compiler build failed.'}
 $libs=@(Get-ChildItem -LiteralPath (Join-Path $src 'lib') -Filter '*.c' | ForEach-Object FullName)
 & cl.exe /nologo /O2 /MT /D_CRT_SECURE_NO_WARNINGS /DLUA_OPNAMES "/I$inc" "/I$src" $core $libs (Join-Path $src 'lua/lua.c') /Fe:lua50.exe
 if ($LASTEXITCODE -ne 0) {throw 'Lua 5.0 interpreter build failed.'}
} finally {Pop-Location}
