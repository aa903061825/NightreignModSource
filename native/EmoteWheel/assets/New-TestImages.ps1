[CmdletBinding()]
param([string]$OutputDirectory = $PSScriptRoot)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
[IO.Directory]::CreateDirectory([IO.Path]::GetFullPath($OutputDirectory)) | Out-Null
function New-Pen([string]$Color,[float]$Width) {
    $pen = [Drawing.Pen]::new([Drawing.ColorTranslator]::FromHtml($Color),$Width)
    $pen.StartCap = [Drawing.Drawing2D.LineCap]::Round
    $pen.EndCap = [Drawing.Drawing2D.LineCap]::Round
    return $pen
}
function Fill-Circle($Graphics,[string]$Color,[float]$X,[float]$Y,[float]$Diameter) {
    $brush = [Drawing.SolidBrush]::new([Drawing.ColorTranslator]::FromHtml($Color))
    $Graphics.FillEllipse($brush,$X,$Y,$Diameter,$Diameter)
    $brush.Dispose()
}
for ($index=0; $index -lt 4; $index++) {
    $bitmap = [Drawing.Bitmap]::new(256,256,[Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $graphics = [Drawing.Graphics]::FromImage($bitmap)
    $graphics.SmoothingMode = [Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $graphics.Clear([Drawing.Color]::Transparent)
    $dark = New-Pen '#203C52' 9
    $light = New-Pen '#FFFFFF' 8
    $accent = New-Pen '#FFC95D' 8
    $palette = @('#82DED3','#FFBDAB','#FFDD78','#A7CEFF')
    Fill-Circle $graphics '#152737' 26 34 210
    Fill-Circle $graphics $palette[$index] 21 24 210
    $graphics.DrawEllipse($dark,21,24,210,210)
    if ($index -eq 0) {
        $graphics.DrawArc($dark,69,83,28,31,190,155)
        $graphics.DrawArc($dark,133,83,28,31,190,155)
        $graphics.DrawArc($dark,83,112,71,52,5,170)
        Fill-Circle $graphics '#59C3B9' 52 123 22
        Fill-Circle $graphics '#59C3B9' 165 123 22
        $graphics.DrawLine($light,207,68,231,45)
        $graphics.DrawLine($light,218,86,247,76)
        $graphics.DrawLine($light,188,52,197,24)
    } elseif ($index -eq 1) {
        $graphics.DrawArc($dark,65,91,31,24,0,175)
        $graphics.DrawArc($dark,137,91,31,24,0,175)
        $graphics.DrawArc($dark,91,122,55,36,5,170)
        $heart = [Drawing.Drawing2D.GraphicsPath]::new()
        $heart.AddBezier(170,44,143,17,159,-4,178,13)
        $heart.AddBezier(178,13,202,-8,226,20,170,62)
        $heart.CloseFigure()
        $brush = [Drawing.SolidBrush]::new([Drawing.ColorTranslator]::FromHtml('#F9708D'))
        $graphics.FillPath($brush,$heart)
        $brush.Dispose()
        $heart.Dispose()
        $graphics.DrawLine($light,94,192,119,173)
        $graphics.DrawLine($light,119,173,142,192)
    } elseif ($index -eq 2) {
        foreach ($x in @(79,147)) {
            $graphics.DrawLine($dark,$x-13,87,$x+13,112)
            $graphics.DrawLine($dark,$x+13,87,$x-13,112)
        }
        $brush = [Drawing.SolidBrush]::new([Drawing.ColorTranslator]::FromHtml('#203C52'))
        $graphics.FillPie($brush,76,111,95,76,0,180)
        $brush.Dispose()
        $graphics.DrawLine($light,87,127,159,127)
        $graphics.DrawLine($accent,30,13,30,42)
        $graphics.DrawLine($accent,16,27,44,27)
        $graphics.DrawLine($accent,226,176,226,205)
        $graphics.DrawLine($accent,212,190,240,190)
    } else {
        Fill-Circle $graphics '#203C52' 71 91 19
        Fill-Circle $graphics '#203C52' 140 91 19
        $graphics.DrawLine($dark,67,76,94,66)
        $graphics.DrawLine($dark,138,66,165,76)
        $graphics.DrawEllipse($dark,101,137,37,42)
        $graphics.DrawLine($light,37,51,18,33)
        $graphics.DrawLine($light,210,52,230,31)
        $graphics.DrawLine($light,225,77,248,65)
        $graphics.DrawArc($light,171,109,38,50,-55,130)
    }
    $path = Join-Path $OutputDirectory ('emote_'+$index+'.png')
    $bitmap.Save($path,[Drawing.Imaging.ImageFormat]::Png)
    $dark.Dispose()
    $light.Dispose()
    $accent.Dispose()
    $graphics.Dispose()
    $bitmap.Dispose()
    Get-Item -LiteralPath $path | Select-Object Name,Length
}
