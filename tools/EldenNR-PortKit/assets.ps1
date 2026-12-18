# EldenNR-PortKit asset gate: ER-format leftovers in new/changed animation and weapon model members.
#   HKX  : TCRF chunk = animation still needs a compendium; without one in the same binder the game
# crashes on load (0xC0000005 seeking hkaAnimationContainer).
#   FLVER: ER full material paths (N:\GR\...) or single-stream ER vertex layouts = invisible model in NR
# . NR equipment uses basename matxml and multi-stream layouts.
# Read-only. Called by `portkit.py assets`; writes one JSON report.
param(
    [Parameter(Mandatory=$true)][string]$Candidate,
    [string]$Base,
    [string]$NativeSfxTextureProfile,
    [Parameter(Mandatory=$true)][string]$Out
)
$ErrorActionPreference = 'Stop'
$projectRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
. (Join-Path $projectRoot 'tools\EldenNR-ComponentReplay\owner_common.ps1')
$request = @{projectRoot = $projectRoot}; Binder-Library
. (Join-Path $PSScriptRoot 'native_sfx_texture_reuse.ps1')
$nativeTextureProfile=Read-NativeSfxTextureProfile $NativeSfxTextureProfile

$items = [Collections.Generic.List[object]]::new()
function Add-Item($level, $check, $object, $message) { $items.Add([ordered]@{level=$level; check=$check; object=$object; message=$message}) }

function Hkx-Tags([byte[]]$b) {
    $tags = @(); $o = 8
    while ($o + 8 -le $b.Length) {
        $size = ((([long]$b[$o]) -band 63) -shl 24) + (([long]$b[$o+1]) -shl 16) + (([long]$b[$o+2]) -shl 8) + [long]$b[$o+3]
        if ($size -lt 8 -or $o + $size -gt $b.Length) { break }
        $tags += [Text.Encoding]::ASCII.GetString($b, $o + 4, 4); $o += $size
    }
    return $tags
}

# "<material leaf>|<streams>" of one effect-model mesh; NR's own S[A]_add_GXFlver models are one packed stream
# (Position, Normal, VertexColor1, UV), so a single stream is native there, not an ER leftover (ERTE Friede s80120)
function Sfx-MeshSig($flver, $mesh) {
    $leaf = (($flver.Materials[$mesh.MaterialIndex].MTD -split '[\\/]')[-1] -replace '\.(matxml|matbin|mtd)$', '').ToLowerInvariant()
    return $leaf + '|' + (@($mesh.VertexBuffers | ForEach-Object { @($flver.BufferLayouts[$_.LayoutIndex] | ForEach-Object { "$($_.Semantic)$($_.Index)/$($_.Type)" }) -join ',' }) -join ' / ')
}

function Base-Members($rel) {
    $map = @{}
    if (-not $Base) { return $map }
    $p = Join-Path $Base $rel
    if (-not (Test-Path -LiteralPath $p)) { return $map }
    foreach ($f in [SoulsFormats.BND4]::Read($p).Files) { $map["$($f.ID)|$($f.Name)"] = HashBytes $f.Bytes }
    return $map
}


# Equipment packing rules cannot reject a byte-identical SFX model already in
# the explicit frozen base. This exception never applies to parts/equipment.
$script:baseSfxModelHashes=$null
$nativeSfxReuse=[Collections.Generic.List[object]]::new()
function Find-ExactBaseSfxModel([string]$hash){
    if(-not$Base){return $null}
    if($null-eq$script:baseSfxModelHashes){
        $script:baseSfxModelHashes=@{}
        $sfx=Join-Path $Base 'sfx'
        if(Test-Path -LiteralPath $sfx){foreach($bank in Get-ChildItem -LiteralPath $sfx -File -Filter '*.ffxbnd.dcx'){
            $beforeHash=HashFile $bank.FullName
            $native=[SoulsFormats.BND4]::Read($bank.FullName)
            foreach($member in $native.Files){if($member.Name.EndsWith('.flver',[StringComparison]::OrdinalIgnoreCase)){
                $h=HashBytes $member.Bytes
                if(-not$script:baseSfxModelHashes.ContainsKey($h)){$script:baseSfxModelHashes[$h]=@{binder=$bank.FullName;binderSha256=$beforeHash;memberName=$member.Name;memberId=$member.ID;sha256=$h}}
            }}
            if((HashFile $bank.FullName)-cne$beforeHash){throw 'Frozen SFX model input changed during audit'}
        }}
    }
    if($script:baseSfxModelHashes.ContainsKey($hash)){return $script:baseSfxModelHashes[$hash]}
    return $null
}

$scanned = 0
$files = Get-ChildItem -LiteralPath $Candidate -Recurse -File | Where-Object { $_.Name -match '\.(anibnd|partsbnd|ffxbnd)\.dcx$' }
foreach ($file in $files) {
    $rel = [IO.Path]::GetRelativePath($Candidate, $file.FullName)
    if ($Base) {
        $bp = Join-Path $Base $rel
        if ((Test-Path -LiteralPath $bp) -and (HashFile $bp) -eq (HashFile $file.FullName)) { continue }
    }
    $before = Base-Members $rel
    $bnd = [SoulsFormats.BND4]::Read($file.FullName)
    $hasCompendium = @($bnd.Files | Where-Object { $_.Name -match '\.compendium$' }).Count -gt 0
    $sfxLeaves = @{}
    $nativeSigs = $null  # filled on first changed effect model: mesh signatures of this bank's unchanged models
    if ($file.Name -match '\.ffxbnd\.dcx$') {
        foreach ($entry in $bnd.Files) {
            $name = $entry.Name.Replace('/','\').Split('\')[-1]
            if (-not $sfxLeaves.ContainsKey($name)) { $sfxLeaves[$name] = [Collections.Generic.List[object]]::new() }
            $sfxLeaves[$name].Add($entry)
        }
    }
    foreach ($m in $bnd.Files) {
        $key = "$($m.ID)|$($m.Name)"
        if ($before.ContainsKey($key) -and $before[$key] -eq (HashBytes $m.Bytes)) { continue }
        $leaf = [IO.Path]::GetFileName($m.Name)
        # ffxbnd members are typed by ID band (tpf 1xxxxx, flver 2xxxxx, anibnd 3xxxxx); a model among the textures
        # never loads (melee-a  thrown hammer; ERTE Friede scythe  s80120 at 116200)
        $band = @{'.tpf'=100000;'.flver'=200000;'.anibnd'=300000}[[IO.Path]::GetExtension($leaf).ToLowerInvariant()]
        if ($file.Name -match '\.ffxbnd\.dcx$' -and $null -ne $band -and ($m.ID -lt $band -or $m.ID -gt $band + 99999)) {
            Add-Item 'FAIL' 'sfx-member-band' "$rel#$($m.ID)" "$leaf 的 Binder 索引不在 $band..$($band + 99999)；特效库按索引区段区分贴图／模型／动画，放错区段不会被当作该类型加载。"
        }
        if ($file.Name -match '\.ffxbnd\.dcx$' -and $m.Name -match '\.(fxr|ffxreslist)$') {
            $scanned++
            $isFxr = $m.Name.EndsWith('.fxr')
            $minimum = $(if ($isFxr) { 0 } else { 400000 })
            $maximum = $minimum + 99999
            if ($m.ID -lt $minimum -or $m.ID -gt $maximum) {
                Add-Item 'FAIL' 'sfx-member-band' "$rel#$($m.ID)" "$leaf 的 Binder 索引不在 $minimum..$maximum；运行时特效编号不能用作成员索引。"
            }
            $short = $m.Name.Replace('/','\').Split('\')[-1]
            $partnerName = [IO.Path]::ChangeExtension($short, $(if ($isFxr) { '.ffxreslist' } else { '.fxr' }))
            $partner = @($sfxLeaves[$partnerName])
            if ($partner.Count -ne 1) {
                Add-Item 'FAIL' 'sfx-member-pair' "$rel#$($m.ID)" "$short 缺少唯一同名 FXR／资源清单配对成员。"
            } elseif (($isFxr -and $partner[0].ID -ne $m.ID + 400000) -or (-not $isFxr -and $m.ID -ne $partner[0].ID + 400000)) {
                Add-Item 'FAIL' 'sfx-member-pair' "$rel#$($m.ID)" "$short 与 $partnerName 的成员索引未遵守资源清单 = FXR + 400000。"
            }
        } elseif ($m.Name -match '\.hkx$') {
            $scanned++
            $tags = Hkx-Tags $m.Bytes
            if ($tags -contains 'TCRF' -and -not $hasCompendium) {
                Add-Item 'FAIL' 'hkx-compendium' "$rel#$($m.ID)" "$leaf 含 TCRF（依赖外部 compendium），本 Binder 没有 compendium；进游戏会闪退。按太阳捕手案例用源 compendium 解码、NR registry 重编码为自包含"
            }
        } elseif ($m.Name -match '\.flver$') {
            $scanned++
            $flver = [SoulsFormats.FLVER2]::Read($m.Bytes)
            $erPaths = @($flver.Materials | Where-Object { $_.MTD -match '^[A-Za-z]:\\' } | ForEach-Object { $_.MTD })
            $single = @($flver.BufferLayouts | Where-Object { $_.Count -gt 1 -and @($_ | Where-Object { $_.Stream -ne 0 }).Count -eq 0 })
            $exactSfx = if ($file.Name -match '\.ffxbnd\.dcx$') { Find-ExactBaseSfxModel (HashBytes $m.Bytes) } else { $null }
            # An effect model byte-identical to one the frozen base ships (NR's own sfxbnd_c0000 carries ER's s88240
            # thrown Smithscript hammer with its full-path material, melee-b ) loads as the base copy does.
            if ($erPaths.Count -and -not $exactSfx) {
                Add-Item 'FAIL' 'flver-material' "$rel#$leaf" "材质仍是 ER 完整路径（$($erPaths[0])）；NR 装备用 basename matxml 与原生 GX，按仕女剑/决斗盾 repair-v3 的材质契约改写"
            }
            $pathSfx = if ($single.Count -and $file.Name -match '\.ffxbnd\.dcx$') { Find-NativeSfxTextureReuse $nativeTextureProfile $rel $leaf $m.Bytes } else { $null }
            if ($exactSfx) { $nativeSfxReuse.Add(@{object="$rel#$leaf";method='EXACT_FROZEN_BASE_SFX_BYTES';provider=$exactSfx}) }
            if ($pathSfx) { $nativeSfxReuse.Add($pathSfx) }
            $sameMaterial = $null
            if ($file.Name -match '\.ffxbnd\.dcx$' -and $before.Count) {
                if ($null -eq $nativeSigs) {
                    $nativeSigs = @{}
                    foreach ($n in $bnd.Files) {
                        if ($n.Name -notmatch '\.flver$' -or $before["$($n.ID)|$($n.Name)"] -ne (HashBytes $n.Bytes)) { continue }
                        $nf = [SoulsFormats.FLVER2]::Read($n.Bytes)
                        foreach ($nm in $nf.Meshes) { $k = Sfx-MeshSig $nf $nm; $mat = $k.Split('|')[0]; if (-not $nativeSigs.ContainsKey($mat)) { $nativeSigs[$mat] = @{} }; $nativeSigs[$mat][$k] = [IO.Path]::GetFileName($n.Name) } }
                }
                $mine = @($flver.Meshes | ForEach-Object { Sfx-MeshSig $flver $_ })
                $known = @($mine | Where-Object { $nativeSigs.ContainsKey($_.Split('|')[0]) })
                if ($mine.Count -and $known.Count -eq $mine.Count -and @($known | Where-Object { -not $nativeSigs[$_.Split('|')[0]].ContainsKey($_) }).Count -eq 0) {
                    $sameMaterial = $nativeSigs[$mine[0].Split('|')[0]][$mine[0]]
                } elseif ($known.Count) {
                    $k = @($known | Where-Object { -not $nativeSigs[$_.Split('|')[0]].ContainsKey($_) })[0]
                    if ($k) {
                        $ref = @($nativeSigs[$k.Split('|')[0]].GetEnumerator())[0]
                        Add-Item 'WARN' 'sfx-material-layout' "$rel#$leaf" "顶点流 $($k.Split('|')[1]) 和本库同材质原生模型（$($ref.Value)：$($ref.Key.Split('|')[1])）不同；着色器按材质读流，v4 的 s80120 套了 S[A] 多流模板后不显示。用 weaponport sfx-model-layout 按同材质模板重排"
                    }
                }
            }
            if ($single.Count -and -not $exactSfx -and -not $pathSfx -and -not $sameMaterial) {
                Add-Item 'FAIL' 'flver-layout' "$rel#$leaf" "$($single.Count) 个顶点布局全部在 stream 0（ER 打包格式）；NR 装备需要原生多流布局，用 FlverMergeTool rigid-rehouse 放入 NR 同手持类型结构"
            }
            # From 0x2001A a mesh box is oriented (Min = half extents, Max = rotation, Unk = center); a 0x20014 corner box
            # carried over by a version bump reads as negative half extents and the mesh is culled (ERTE Friede s80120)
            if ($flver.Header.Version -ge 0x2001A) {
                $neg = @($flver.Meshes | Where-Object { $_.BoundingBox -and $_.Vertices.Count -and ($_.BoundingBox.Min.X -lt 0 -or $_.BoundingBox.Min.Y -lt 0 -or $_.BoundingBox.Min.Z -lt 0) })
                if ($neg.Count) {
                    Add-Item 'FAIL' 'flver-bounds' "$rel#$leaf" "$($neg.Count) 个网格的包围盒半边长为负（$($neg[0].BoundingBox.Min)），是旧版角点包围盒；按顶点重算（weaponport models.ps1 / sfx-model-layout.ps1）"
                }
            }
        }
    }
}
# Only inspect a changed CHDF music controller, not unrelated event edits.
$peerEventPath = Join-Path $Candidate 'event/common.emevd.dcx'
if (Test-Path -LiteralPath $peerEventPath -PathType Leaf) {
    try {
        function Export-PeerMusicEvent($event) {
            if ($null -eq $event) { return $null }
            return @{id=$event.ID;rest=[int]$event.RestBehavior;
                instructions=@($event.Instructions | ForEach-Object {
                    @{bank=$_.Bank;id=$_.ID;layer=$_.Layer;args=[Convert]::ToBase64String($_.ArgData)}
                });parameters=@($event.Parameters | ForEach-Object {
                    @{InstructionIndex=$_.InstructionIndex;TargetStartByte=$_.TargetStartByte;SourceStartByte=$_.SourceStartByte;ByteCount=$_.ByteCount;UnkID=$_.UnkID}
                })}
        }
        $event = @([SoulsFormats.EMEVD]::Read($peerEventPath).Events | Where-Object ID -eq 89840241)
        if ($event.Count -eq 1) {
            $cragConsumers = @($event[0].Instructions | Where-Object {
                $_.Bank -eq 4 -and $_.ID -eq 5 -and $_.ArgData.Length -ge 12 -and [BitConverter]::ToInt32($_.ArgData,8) -eq 42652208
            })
            if ($cragConsumers.Count) {
                $selected = Export-PeerMusicEvent $event[0]
                $changed = $true
                if ($Base -and (Test-Path -LiteralPath (Join-Path $Base 'event/common.emevd.dcx'))) {
                    $beforeEvent = @([SoulsFormats.EMEVD]::Read((Join-Path $Base 'event/common.emevd.dcx')).Events | Where-Object ID -eq 89840241)
                    if ($beforeEvent.Count -eq 1) {
                        # Stable ordered instruction signatures avoid hashtable key order.
                        $beforeSignature = @($beforeEvent[0].Instructions | ForEach-Object { "$($_.Bank):$($_.ID):$($_.Layer):$([Convert]::ToBase64String($_.ArgData))" }) -join '|'
                        $afterSignature = @($event[0].Instructions | ForEach-Object { "$($_.Bank):$($_.ID):$($_.Layer):$([Convert]::ToBase64String($_.ArgData))" }) -join '|'
                        $changed = $beforeSignature -cne $afterSignature
                    }
                }
                if ($changed) {
                    $evidencePrefix = Join-Path (Split-Path $Out -Parent) ([IO.Path]::GetFileNameWithoutExtension($Out) + '-peer-music')
                    $selected | ConvertTo-Json -Depth 15 | Set-Content -LiteralPath ($evidencePrefix + '-event.json') -Encoding utf8
                    if (!$env:NR_PEER_MUSIC_TEST) { throw 'Supply the event checker via NR_PEER_MUSIC_TEST' }
                    & python $env:NR_PEER_MUSIC_TEST --event ($evidencePrefix + '-event.json') --report ($evidencePrefix + '.json') | Out-Null
                    if ($LASTEXITCODE -ne 0) { Add-Item 'FAIL' 'cragblade-peer-music' 'event/common.emevd.dcx:89840241' "Typed music controller failed roster/lifetime cases; see $evidencePrefix.json" }
                }
            }
        }
    } catch { Add-Item 'FAIL' 'cragblade-peer-music' 'event/common.emevd.dcx:89840241' $_.Exception.Message }
}
$fails = @($items | Where-Object level -eq 'FAIL').Count
if($nativeTextureProfile){foreach($key in $nativeTextureProfile.entries.Keys){Need ($nativeTextureProfile.used.Contains($key)) "Native SFX profile selector was not checked: $key"}}
$report = [ordered]@{schema='EldenNR.PortKit.Assets.v1'; candidate=$Candidate; base=$Base; result=$(if ($fails) {'FAIL'} else {'PASS'}); scannedMembers=$scanned; items=$items; exactBaseSfxModelReuse=@($nativeSfxReuse)}
$report | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $Out -Encoding utf8
Write-Output "$($report.result)|assets|FAIL=$fails|WARN=$(@($items | Where-Object level -eq 'WARN').Count)|scanned=$scanned|out=$Out"
