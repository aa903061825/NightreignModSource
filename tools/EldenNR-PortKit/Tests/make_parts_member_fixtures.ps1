param([Parameter(Mandatory)][string]$Root)
$ErrorActionPreference='Stop'
$lib=Join-Path $PSScriptRoot '../../BinderMergeTool/bin/Release/net8.0'
[void][Runtime.InteropServices.NativeLibrary]::Load((Join-Path $lib 'oo2core_9_win64.dll'))
Add-Type -Path (Join-Path $lib 'SoulsFormats.dll')
function Add-Member($binder,$id,$name,$text) {
    $binder.Files.Add([SoulsFormats.BinderFile]::new([SoulsFormats.Binder+FileFlags]2,$id,$name,[Text.Encoding]::UTF8.GetBytes($text)))
}
foreach($label in @('base','candidate')) {
    $dir=Join-Path $Root "$label/parts"
    [IO.Directory]::CreateDirectory($dir)|Out-Null
    $file=Join-Path $dir $(if($label-eq'base'){'bd_m_7240.partsbnd.dcx'}else{'bd_m_7241.partsbnd.dcx'})
    if(Test-Path -LiteralPath $file){throw 'Use a fresh fixture root'}
    $binder=[SoulsFormats.BND4]::new()
    Add-Member $binder 0 'W:\PARTS\BD_M_7241.FLVER' "flver-$label"
    Add-Member $binder 1 'W:\PARTS\BD_M_7241.TPF' "tpf-$label"
    $inner=[SoulsFormats.BND4]::new()
    Add-Member $inner 0 'W:\PARTS\BD_M_7241\HKX\SKELETON.HKX' "skeleton-$label"
    Add-Member $inner 1 'W:\PARTS\BD_M_7241\HKX\A000_000000.HKX' "animation-$label"
    $binder.Files.Add([SoulsFormats.BinderFile]::new([SoulsFormats.Binder+FileFlags]2,2,'W:\PARTS\BD_M_7241.anibnd',$inner.Write()))
    $binder.Write($file)
}
