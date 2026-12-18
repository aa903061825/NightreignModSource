param(
    [Parameter(Mandatory)][string]$BasePak,
    [Parameter(Mandatory)][string]$AuthoredType,
    [string]$Output = (Join-Path $PSScriptRoot '..\assets\abyss_ui.pak')
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
function Get-Sha256([string]$Path) {
    $stream = [IO.File]::OpenRead($Path)
    try {
        $hasher = [Security.Cryptography.SHA256]::Create()
        try { return [BitConverter]::ToString($hasher.ComputeHash($stream)).Replace('-', '').ToLowerInvariant() }
        finally { $hasher.Dispose() }
    } finally { $stream.Dispose() }
}
if (-not [IO.File]::Exists($BasePak)) { throw "Missing base AWPK: $BasePak" }
if (-not [IO.File]::Exists($AuthoredType)) { throw "Missing approved v65 title: $AuthoredType" }
$source = [IO.File]::ReadAllBytes($BasePak)
if ([Text.Encoding]::ASCII.GetString($source, 0, 4) -ne 'AWPK') { throw 'Invalid source AWPK' }
$count = [BitConverter]::ToUInt32($source, 8)
if ($count -ne 79 -or [BitConverter]::ToUInt32($source, 12 + 56) -ne 4752) {
    throw 'Unexpected v11r7 sprite table'
}
$original = [Drawing.Bitmap]::new($AuthoredType)
try {
    if ($original.Width -ne 1920 -or $original.Height -ne 1080) { throw 'Unexpected authored canvas size' }
    $bitmap = [Drawing.Bitmap]::new(1920, 1080, [Drawing.Imaging.PixelFormat]::Format32bppArgb)
    try {
        $graphics = [Drawing.Graphics]::FromImage($bitmap)
        try { $graphics.DrawImageUnscaled($original, 0, 0) } finally { $graphics.Dispose() }
        $rectangle = [Drawing.Rectangle]::new(0, 0, 1920, 1080)
        $locked = $bitmap.LockBits($rectangle, [Drawing.Imaging.ImageLockMode]::ReadOnly,
            [Drawing.Imaging.PixelFormat]::Format32bppArgb)
        try {
            $rgba = [byte[]]::new(1920 * 1080 * 4)
            [Runtime.InteropServices.Marshal]::Copy($locked.Scan0, $rgba, 0, $rgba.Length)
            for ($index = 0; $index -lt $rgba.Length; $index += 4) {
                $blue = $rgba[$index]
                $rgba[$index] = $rgba[$index + 2]
                $rgba[$index + 2] = $blue
            }
        } finally { $bitmap.UnlockBits($locked) }
    } finally { $bitmap.Dispose() }
} finally { $original.Dispose() }

$shift = 60
$new = [byte[]]::new($source.Length + $shift + $rgba.Length)
[Array]::Copy($source, 0, $new, 0, 12 + $count * 60)
[Array]::Copy([BitConverter]::GetBytes([uint32]($count + 1)), 0, $new, 8, 4)
for ($entry = 0; $entry -lt $count; $entry++) {
    $location = 12 + $entry * 60 + 56
    $offset = [BitConverter]::ToUInt32($source, $location)
    [Array]::Copy([BitConverter]::GetBytes([uint32]($offset + $shift)), 0, $new, $location, 4)
}
$newEntry = 12 + $count * 60
[Array]::Copy([Text.Encoding]::ASCII.GetBytes('V65_FINAL_TYPE'), 0, $new, $newEntry, 14)
[Array]::Copy([BitConverter]::GetBytes([uint32]1920), 0, $new, $newEntry + 48, 4)
[Array]::Copy([BitConverter]::GetBytes([uint32]1080), 0, $new, $newEntry + 52, 4)
[Array]::Copy([BitConverter]::GetBytes([uint32]($source.Length + $shift)), 0, $new, $newEntry + 56, 4)
[Array]::Copy($source, 12 + $count * 60, $new, 12 + ($count + 1) * 60,
    $source.Length - 12 - $count * 60)
[Array]::Copy($rgba, 0, $new, $source.Length + $shift, $rgba.Length)
[IO.File]::WriteAllBytes($Output, $new)
Write-Output ([pscustomobject]@{
    Output = (Resolve-Path $Output).Path
    SHA256 = Get-Sha256 $Output
    BaseSHA256 = Get-Sha256 $BasePak
    AuthoredSHA256 = Get-Sha256 $AuthoredType
    Sprites = $count + 1
})
