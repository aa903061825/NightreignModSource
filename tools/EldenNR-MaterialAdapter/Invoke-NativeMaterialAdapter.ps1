[CmdletBinding()]
param([Parameter(Mandatory)][string]$Config)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
[Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
$OutputEncoding = [Console]::OutputEncoding
$c = Get-Content -LiteralPath $Config -Raw -Encoding utf8 | ConvertFrom-Json -AsHashtable
function Hash([byte[]]$Bytes) { [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($Bytes)).ToLowerInvariant() }
function FileHash([string]$Path) { (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant() }
function RequireHash([string]$Path,[string]$Expected) {
    if ([string]::IsNullOrWhiteSpace($Expected) -or (FileHash $Path) -ne $Expected.ToLowerInvariant()) { throw "Input identity mismatch: $Path" }
}
function Leaf([string]$Name) { [IO.Path]::GetFileName($Name).ToLowerInvariant() }
function UniqueMember($Binder,[string]$Name) {
    $f = @($Binder.Files | Where-Object { (Leaf $_.Name) -eq $Name.ToLowerInvariant() })
    if ($f.Count -ne 1) { throw "Expected one member: $Name, found $($f.Count)" }
    return $f[0]
}
function SetTypedParam($Mat,[string]$Name,$Value) {
    $p = @($Mat.Params | Where-Object Name -CEQ $Name)
    if ($p.Count -ne 1) { throw "Unknown/ambiguous donor parameter: $Name" }
    $p = $p[0]
    if ($p.Value -is [Array]) {
        if (@($Value).Count -ne $p.Value.Length) { throw "Vector dimension mismatch: $Name" }
        $v = [Array]::CreateInstance($p.Value.GetType().GetElementType(),$p.Value.Length)
        for ($i=0;$i -lt $v.Length;$i++) { $v.SetValue([Convert]::ChangeType($Value[$i],$p.Value.GetType().GetElementType(),[Globalization.CultureInfo]::InvariantCulture),$i) }
        $p.Value = $v
    } else { $p.Value = [Convert]::ChangeType($Value,$p.Value.GetType(),[Globalization.CultureInfo]::InvariantCulture) }
}
function CommitBinder($Before,$After,[string]$Output,$Changed) {
    New-Item -ItemType Directory -Path (Split-Path -Parent $Output) -Force | Out-Null
    if (Test-Path -LiteralPath $Output) { throw "Refuse output overwrite: $Output" }
    $After.Write($Output)
    $rb = [SoulsFormats.BND4]::Read($Output)
    if ($rb.Files.Count -ne $Before.Files.Count) { throw 'Binder member count changed' }
    for ($i=0;$i -lt $rb.Files.Count;$i++) {
        $a=$Before.Files[$i]; $b=$rb.Files[$i]
        if ($a.ID -ne $b.ID -or $a.Name -cne $b.Name -or $a.Flags -ne $b.Flags) { throw "Binder metadata changed: $Output member $i" }
        $expected = if($Changed.ContainsKey($a.Name)) { $Changed[$a.Name] } else { Hash $a.Bytes }
        if ((Hash $b.Bytes) -ne $expected) { throw "Binder preservation/readback failure: $($a.Name)" }
    }
    return [ordered]@{path=$Output;sha256=(FileHash $Output);memberCount=$rb.Files.Count;changedMembers=@($Changed.Keys);unrelatedMembersPreserved=$true}
}
Add-Type -Path $c.libraryPath
[SoulsFormats.Oodle]::Oodle9Ptr = [Runtime.InteropServices.NativeLibrary]::Load($c.oodlePath)
RequireHash $c.donor.path $c.donor.sha256
$donorBytes = [IO.File]::ReadAllBytes($c.donor.path)
$donor = [SoulsFormats.MATBIN]::Read($donorBytes)
if ($donor.ShaderPath -cne $c.donor.shaderPath) { throw 'Donor shader contract mismatch' }
$matPath = Join-Path $c.sourceOverlay $c.materialBinder.path
RequireHash $matPath $c.materialBinder.sha256
$matBefore = [SoulsFormats.BND4]::Read($matPath)
$matAfter = [SoulsFormats.BND4]::Read($matPath)
$matChanges = @{}; $adapted = @{}; $matProof = [Collections.Generic.List[object]]::new()
foreach ($map in $c.materials) {
    $sf = UniqueMember $matBefore $map.member
    $src = [SoulsFormats.MATBIN]::Read($sf.Bytes)
    if ($src.ShaderPath -cne $map.expectedSourceShader) { throw "Stale source material: $($map.member)" }
    $dst = [SoulsFormats.MATBIN]::Read($donorBytes)
    $dst.SourcePath = $src.SourcePath
    foreach ($name in $c.copyCommonParameters) {
        $sp = @($src.Params | Where-Object Name -CEQ $name)
        if ($sp.Count -ne 1) { throw "Missing declared common parameter: $name" }
        SetTypedParam $dst $name $sp[0].Value
    }
    foreach ($name in $c.parameterOverrides.Keys) { SetTypedParam $dst $name $c.parameterOverrides[$name] }
    foreach ($sampler in $dst.Samplers) {
        if (-not $c.samplerMap.ContainsKey($sampler.Type)) { throw "Unmapped native sampler: $($sampler.Type)" }
        $sourceName = $c.samplerMap[$sampler.Type]
        $ss = @($src.Samplers | Where-Object Type -CEQ $sourceName)
        if ($ss.Count -ne 1) { throw "Missing source sampler: $sourceName" }
        $sampler.Path = $ss[0].Path
    }
    $bytes=$dst.Write(); $readback=[SoulsFormats.MATBIN]::Read($bytes)
    if ((Hash $readback.Write()) -ne (Hash $bytes)) { throw 'MATBIN canonical roundtrip mismatch' }
    (UniqueMember $matAfter $map.member).Bytes=$bytes
    $matChanges[$sf.Name]=Hash $bytes
    $key=$map.flverMaterial.ToLowerInvariant(); $adapted[$key]=$readback
    $matProof.Add([ordered]@{member=$sf.Name;beforeSha256=(Hash $sf.Bytes);afterSha256=(Hash $bytes);shader=$readback.ShaderPath;samplers=@($readback.Samplers|ForEach-Object {@{name=$_.Type;path=$_.Path}});sourceParametersNotDeclaredEquivalent=$true})
}
$proof=[Collections.Generic.List[object]]::new()
foreach ($part in $c.parts) {
    $input=Join-Path $c.sourceOverlay $part.path
    RequireHash $input $part.sha256
    $before=[SoulsFormats.BND4]::Read($input); $after=[SoulsFormats.BND4]::Read($input)
    $changed=@{}; $models=[Collections.Generic.List[object]]::new(); $textureNames=@{}
    foreach ($tf in @($before.Files|Where-Object Name -Match '\.tpf$')) {
        foreach($tx in ([SoulsFormats.TPF]::Read($tf.Bytes)).Textures) { $textureNames[$tx.Name.ToLowerInvariant()]=$true }
    }
    foreach($mf in @($before.Files|Where-Object Name -Match '\.flver$')) {
        $original=[SoulsFormats.FLVER2]::Read($mf.Bytes)
        $model=[SoulsFormats.FLVER2]::Read($mf.Bytes)
        $indices=[Collections.Generic.List[int]]::new()
        for($mi=0;$mi -lt $model.Materials.Count;$mi++) {
            $material=$model.Materials[$mi]; $key=(Leaf $material.MTD)
            if(-not $adapted.ContainsKey($key)) { continue }
            $native=$adapted[$key]; $indices.Add($mi)
            $material.Textures.Clear()
            foreach($sampler in $native.Samplers) {
                $tn=[IO.Path]::GetFileNameWithoutExtension($sampler.Path).ToLowerInvariant()
                if(-not $textureNames.ContainsKey($tn) -and -not $textureNames.ContainsKey($tn+'_l') -and $tn -notin $c.nativeTextureNames) { throw "Unresolved sampler $tn in $($part.path)" }
                $texture=[SoulsFormats.FLVER2+Texture]::new()
                $texture.ParamName=$sampler.Type
                $texture.Path=''
                $texture.TilingScale=[Numerics.Vector2]::new(1,1)
                $material.Textures.Add($texture)
            }
        }
        if($indices.Count -eq 0) { continue }
        $outBytes=$model.Write(); $check=[SoulsFormats.FLVER2]::Read($outBytes)
        foreach($mi in $indices) {
            $m=$check.Materials[$mi]; $expected=$adapted[(Leaf $m.MTD)]
            $names=@($m.Textures|ForEach-Object {$_.ParamName})
            if(($names -join '|') -cne (($expected.Samplers|ForEach-Object {$_.Type}) -join '|')) { throw 'FLVER native sampler readback mismatch' }
            if(@($m.Textures|Where-Object Path -NE '').Count -ne 0) { throw 'Unexpected texture path override' }
            $check.Materials[$mi]=$original.Materials[$mi]
        }
        # Reverting only the declared material edits must reproduce the complete
        # original canonical serialization, including all geometry/GX/skeleton data.
        if((Hash $check.Write()) -ne (Hash $original.Write())) { throw "Non-material FLVER domain changed: $($mf.Name)" }
        (UniqueMember $after (Leaf $mf.Name)).Bytes=$outBytes; $changed[$mf.Name]=Hash $outBytes
        $models.Add([ordered]@{member=$mf.Name;materialIndices=$indices.ToArray();nonMaterialDomainsPreserved=$true;samplersResolved=$true;beforeSha256=(Hash $mf.Bytes);afterSha256=(Hash $outBytes)})
    }
    if($changed.Count -eq 0) { throw "No declared material consumers found: $($part.path)" }
    $bp=CommitBinder $before $after (Join-Path $c.outputOverlay $part.path) $changed
    $proof.Add([ordered]@{binder=$bp;models=$models.ToArray()})
}
$matResult=CommitBinder $matBefore $matAfter (Join-Path $c.outputOverlay $c.materialBinder.path) $matChanges
RequireHash $matPath $c.materialBinder.sha256
foreach($part in $c.parts) { RequireHash (Join-Path $c.sourceOverlay $part.path) $part.sha256 }
$report=[ordered]@{schema='EldenNR.NativeMaterialAdapter.v1';status='STATIC_PASS';gameplay='PENDING_USER_TEST';sourceOverlay=$c.sourceOverlay;outputOverlay=$c.outputOverlay;donorSha256=$c.donor.sha256;nativeShader=$donor.ShaderPath;materials=$matProof.ToArray();materialBinder=$matResult;parts=$proof.ToArray();protectedSourceFilesUnchanged=$true;visualEquivalenceClaimed=$false}
New-Item -ItemType Directory -Path (Split-Path -Parent $c.reportPath) -Force|Out-Null
$report|ConvertTo-Json -Depth 20|Set-Content -LiteralPath $c.reportPath -Encoding utf8
Write-Output "STATIC_PASS: $($matChanges.Count) material entries; $($c.parts.Count) parts binders; source unchanged; gameplay pending."
