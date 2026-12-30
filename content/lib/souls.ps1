$ErrorActionPreference = 'Stop'
if (-not $env:NR_SOULS_DLL) { throw 'Set NR_SOULS_DLL to the path of Andre.SoulsFormats.dll' }
if ($env:NR_OODLE_DLL) { [void][System.Runtime.InteropServices.NativeLibrary]::Load($env:NR_OODLE_DLL) }
Add-Type -Path $env:NR_SOULS_DLL
