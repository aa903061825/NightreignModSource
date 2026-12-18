# A private NR SFX model may retain the native stream layout while changing
# only proven material texture paths. Never applies to equipment or geometry.
function Read-NativeSfxTextureProfile([string]$path) {
    if (-not $path) { return $null }
    $p=Get-Content -LiteralPath $path -Raw -Encoding UTF8|ConvertFrom-Json
    Need ($p.schema -ceq 'EldenNR.NativeSfxTexturePathReuse.v1' -and $p.sourceGame -ceq 'nr') 'Unsupported native SFX profile'
    Need ($p.sourceGamePath -cmatch '^/sfx/sfxbnd_[A-Za-z0-9_]+\.ffxbnd\.dcx$') 'Native SFX source path required'
    $sourceBytes=[IO.File]::ReadAllBytes($p.sourceBinder.path)
    Need ((HashBytes $sourceBytes)-ceq$p.sourceBinder.sha256) 'Stale native SFX source binder'
    $b=[SoulsFormats.BND4]::Read($sourceBytes)
    $sources=@{};foreach($m in $b.Files){$leaf=$m.Name.Replace('/','\').Split('\')[-1];if(-not$sources.ContainsKey($leaf)){$sources[$leaf]=@()};$sources[$leaf]+=@($m)}
    $keys=@{};foreach($e in $p.models){$key=$e.candidateBinder.Replace('/','\')+'#'+$e.candidateMember;Need (-not$keys.ContainsKey($key)) 'Duplicate native SFX model selector';$keys[$key]=$e}
    return @{profile=$p;sources=$sources;entries=$keys;used=[Collections.Generic.HashSet[string]]::new()}
}
function Find-NativeSfxTextureReuse($profile,[string]$rel,[string]$leaf,[byte[]]$bytes) {
    if($null-eq$profile){return $null}
    $key=$rel.Replace('/','\')+'#'+$leaf
    if(-not$profile.entries.ContainsKey($key)){return $null}
    Need ($rel.Replace('/','\')-cmatch '^sfx\\[^\\]+\.ffxbnd\.dcx$') 'Texture-path reuse is SFX-only'
    $e=$profile.entries[$key];Need ((HashBytes $bytes)-ceq$e.candidateSha256) 'Stale private SFX model'
    Need ($profile.sources.ContainsKey($e.sourceMember)-and$profile.sources[$e.sourceMember].Count-eq1) 'Native model source ambiguous or absent'
    $src=$profile.sources[$e.sourceMember][0].Bytes
    Need ((HashBytes $src)-ceq$e.sourceSha256) 'Stale native model source'
    $proofBytes=[IO.File]::ReadAllBytes($e.patchProof.path)
    Need ((HashBytes $proofBytes)-ceq$e.patchProof.sha256) 'Stale texture-path proof'
    $proof=[Text.Encoding]::UTF8.GetString($proofBytes)|ConvertFrom-Json
    Need ($proof.schema-ceq'EldenNR.NativeFlverTexturePathPatch.v1'-and$proof.status-ceq'NATIVE_TEXTURE_PATH_BYTE_PATCH_PASS') 'Native texture-path proof required'
    Need ($proof.sourceSha256-ceq$e.sourceSha256-and$proof.outputSha256-ceq$e.candidateSha256) 'Proof model hashes differ'
    Need ($proof.edits.Count-gt0-and$src.Length-eq$bytes.Length) 'Nonempty native in-place path edits required'
    $inverse=[byte[]]$bytes.Clone();$occupied=[Collections.Generic.HashSet[int]]::new()
    $sourceModel=[SoulsFormats.FLVER2]::Read($src);$finalModel=[SoulsFormats.FLVER2]::Read($bytes)
    Need ($sourceModel.Header.Version-eq131105-and$finalModel.Header.Version-eq131105) 'Native NR SFX model version required'
    foreach($edit in $proof.edits){
        Need ($edit.encoding-ceq'utf-16'-or$edit.encoding-ceq'us-ascii') 'Unsupported texture encoding'
        $enc=if($edit.encoding-ceq'utf-16'){[Text.Encoding]::Unicode}else{[Text.Encoding]::ASCII}
        $before=[Convert]::FromHexString($edit.beforeHex);$after=[Convert]::FromHexString($edit.afterHex)
        Need ($before.Length-eq$after.Length-and$edit.before.Length-eq$edit.after.Length) 'Equal-length path edits required'
        Need ([Convert]::ToHexString($enc.GetBytes($edit.before+[char]0))-ceq$edit.beforeHex-and[Convert]::ToHexString($enc.GetBytes($edit.after+[char]0))-ceq$edit.afterHex) 'Proof is not an exact material string edit'
        Need ($edit.offset-ge0-and$edit.offset+$after.Length-le$bytes.Length) 'Texture edit outside model'
        for($i=0;$i-lt$after.Length;$i++){Need ($occupied.Add([int]($edit.offset+$i))) 'Overlapping texture edit';Need ($src[$edit.offset+$i]-eq$before[$i]-and$bytes[$edit.offset+$i]-eq$after[$i]) 'Native string pre/post bytes differ'}
        [Buffer]::BlockCopy($before,0,$inverse,[int]$edit.offset,$before.Length)
        $matches=0;foreach($mat in $sourceModel.Materials){foreach($t in $mat.Textures){if($t.Path-ceq$edit.before){$t.Path=$edit.after;$matches++}}}
        Need ($matches-gt0) 'No typed material texture consumer'
    }
    Need ((HashBytes $inverse)-ceq(HashBytes $src)) 'Geometry or unselected native storage changed'
    Need ((ConvertTo-Json -InputObject @($sourceModel.Materials) -Depth 30 -Compress)-ceq(ConvertTo-Json -InputObject @($finalModel.Materials) -Depth 30 -Compress)) 'Unselected material semantics changed'
    [void]$profile.used.Add($key)
    return @{object=$key;method='PINNED_NATIVE_NR_SFX_TEXTURE_PATHS_ONLY';sourceBinder=$profile.profile.sourceBinder;sourceMember=$e.sourceMember;sourceSha256=$e.sourceSha256;candidateSha256=$e.candidateSha256;inverseBytesEqual=$true;typedMaterialReadback=$true;gameplayVerified=$false}
}
