function Tpf-TextureState($texture) {
    $header=if($null-ne$texture.Header){[ordered]@{Width=$texture.Header.Width;Height=$texture.Header.Height;TextureCount=$texture.Header.TextureCount;Unk1=$texture.Header.Unk1;Unk2=$texture.Header.Unk2;Remap=$texture.Header.Remap;DXGIFormat=$texture.Header.DXGIFormat}}else{$null}
    $floats=if($null-ne$texture.FloatStruct){[ordered]@{Unk00=$texture.FloatStruct.Unk00;ValueBits=@($texture.FloatStruct.Values|ForEach-Object {[BitConverter]::SingleToInt32Bits([single]$_)})}}else{$null}
    return [ordered]@{Name=$texture.Name;Platform=[int]$texture.Platform;Format=[int]$texture.Format;Type=[int]$texture.Type;Mipmaps=[int]$texture.Mipmaps;Flags1=[int]$texture.Flags1;DdsSha256=(HashBytes $texture.Bytes);Header=$header;FloatStruct=$floats}
}
function Tpf-TextureHash($texture) {HashBytes $utf8.GetBytes((Json (Tpf-TextureState $texture)))}
function Tpf-State($tpf) {
    return [ordered]@{Platform=[int]$tpf.Platform;Encoding=[int]$tpf.Encoding;Flag2=[int]$tpf.Flag2;CompressionType=$tpf.Compression.GetType().FullName;Compression=(Json $tpf.Compression);Textures=@($tpf.Textures|ForEach-Object {Tpf-TextureState $_})}
}
function Sync-StructuredTpf($entry) {
    if([bool](Value $entry 'serialized' $false)){return}
    $expected=Json (Tpf-State $entry.object)
    $bytes=$entry.object.Write()
    $check=[SoulsFormats.TPF]::Read($bytes)
    Need ((Json (Tpf-State $check))-ceq$expected) 'TPF readback changed complete texture/container metadata or untouched texture values'
    $entry.member.Bytes=$bytes;$entry.serialized=$true
}
function Apply-TpfRenames($task,$entry,[string]$unit,$changed,[int]$id) {
    $spec=$task.spec;$object=$entry.object
    $donorPath=Resolve-Reference $task $spec.payload
    $beforeSource=Value $spec 'beforePayload'
    Need (-not[string]::IsNullOrWhiteSpace($beforeSource)) 'TPF rename requires a declared beforePayload for complete source metadata'
    Need (@($spec.renames).Count-gt0) 'TPF rename requires at least one explicit texture operation'
    $beforePath=Resolve-Reference $task $beforeSource
    Need ((HashFile $donorPath)-ceq$spec.acceptedSha256) 'TPF accepted payload identity differs'
    Need ((HashFile $beforePath)-ceq$spec.beforeSha256) 'TPF source-before payload identity differs'
    $donor=[SoulsFormats.TPF]::Read($donorPath);$before=[SoulsFormats.TPF]::Read($beforePath)
    Need ($object.Platform-eq$donor.Platform-and$object.Encoding-eq$donor.Encoding-and$object.Flag2-eq$donor.Flag2) 'TPF platform/name-encoding contract differs'
    foreach($rename in $spec.renames){
        $preserve=Value $rename 'preserveModifiedSource' $false
        $src=@($object.Textures|Where-Object Name -ceq $rename.beforeName)
        $dst=@($object.Textures|Where-Object Name -ceq $rename.afterName)
        $wanted=@($donor.Textures|Where-Object Name -ceq $rename.afterName)
        $original=@($before.Textures|Where-Object Name -ceq $rename.beforeName)
        Need ($rename.beforeName-cne$rename.afterName-and$src.Count-le1-and$dst.Count-le1-and$wanted.Count-eq1-and$original.Count-eq1) 'TPF rename identities are missing or ambiguous'
        $desired=$wanted[0]
        Need ((HashBytes $original[0].Bytes)-ceq$rename.beforeDdsSha256-and(HashBytes $desired.Bytes)-ceq$rename.afterDdsSha256) 'TPF declared source/desired DDS identity differs'
        $desiredHash=Tpf-TextureHash $desired;$originalHash=Tpf-TextureHash $original[0]
        if($dst.Count-and(Tpf-TextureHash $dst[0])-cne$desiredHash){Conflict $task "$unit/texture/$($rename.afterName)" $null (Tpf-TextureState $dst[0]) (Tpf-TextureState $desired) 'PRIVATE_TEXTURE_CONTENT_OR_METADATA_CONFLICT';continue}
        $removeSource=$false
        if($src.Count){
            $sourceHash=Tpf-TextureHash $src[0]
            if($sourceHash-ceq$originalHash){$removeSource=$true}
            elseif($preserve-isnot[bool]-or-not$preserve){Conflict $task "$unit/texture/$($rename.beforeName)" (Tpf-TextureState $original[0]) (Tpf-TextureState $src[0]) $null 'SHARED_TEXTURE_CONTENT_OR_METADATA_CHANGED';continue}
            else{$script:resolutions.Add(@{componentId=$task.componentId;unit="$unit/texture/$($rename.beforeName)";resolution='MODIFIED_SHARED_TEXTURE_RETAINED_ALONGSIDE_EXACT_PRIVATE_TEXTURE';preservedTextureHash=$sourceHash;privateTexture=$rename.afterName;privateTextureHash=$desiredHash})}
        }elseif(-not$dst.Count){Conflict $task "$unit/texture/$($rename.beforeName)" 'source or accepted destination texture' $null $rename.afterName;continue}
        if($removeSource){[void]$object.Textures.Remove($src[0])}
        if(-not$dst.Count){$object.Textures.Add($desired)}
        if($removeSource-or-not$dst.Count){$entry.serialized=$false;[void]$changed.Add($id);$script:applied++}else{$script:reused++}
    }
}
function Apply-TpfMemberFields($task,$entry,[string]$unit,$changed,[int]$id) {
    $spec=$task.spec;$object=$entry.object
    foreach($textureSpec in $spec.textures){
        $found=@($object.Textures|Where-Object Name -ceq $textureSpec.name)
        if($found.Count-ne1){Conflict $task "$unit/texture/$($textureSpec.name)" 1 $found.Count 'unique texture' 'TPF_TEXTURE_IDENTITY_CONFLICT';continue}
        $texture=$found[0]
        foreach($field in $textureSpec.fields){
            if($field.field-ceq'DDSBytes'){
                $current=HashBytes $texture.Bytes
                if($current-ceq$field.after){$script:reused++;continue}
                if($current-cne$field.before){Conflict $task "$unit/texture/$($textureSpec.name)/DDSBytes" $field.before $current $field.after 'TPF_DDS_BYTES_CONFLICT';continue}
                $sourcePath=Resolve-Reference $task $spec.payloadBinder
                if(-not$script:assetBinders.ContainsKey($sourcePath)){$script:assetBinders[$sourcePath]=[SoulsFormats.BND4]::Read($sourcePath)}
                $sourceMembers=@($script:assetBinders[$sourcePath].Files|Where-Object {$_.Name-ceq$spec.payloadMemberName-and$_.ID-eq$spec.payloadMemberId})
                Need ($sourceMembers.Count-eq1-and(HashBytes $sourceMembers[0].Bytes)-ceq$spec.acceptedMemberSha256) 'TPF DDS source member identity differs'
                $sourceTpf=[SoulsFormats.TPF]::Read($sourceMembers[0].Bytes);$sourceTextures=@($sourceTpf.Textures|Where-Object Name -ceq $textureSpec.name)
                Need ($sourceTextures.Count-eq1-and(HashBytes $sourceTextures[0].Bytes)-ceq$field.after) 'TPF DDS source texture identity differs'
                $texture.Bytes=[byte[]]$sourceTextures[0].Bytes.Clone();$entry.serialized=$false;[void]$changed.Add($id);$script:applied++;continue
            }
            Need ($field.field-ceq'Format') 'TPF_MEMBER_FIELDS supports only explicit Format and DDSBytes'
            $before=[byte]$field.before;$after=[byte]$field.after;$current=[byte]$texture.Format
            if($current-eq$after){$script:reused++;continue}
            if($current-ne$before){Conflict $task "$unit/texture/$($textureSpec.name)/Format" $before $current $after 'TPF_FORMAT_CONFLICT';continue}
            $texture.Format=$after;$entry.serialized=$false;[void]$changed.Add($id);$script:applied++
        }
    }
}
function Parse-TextureResourceList([byte[]]$bytes) {
    $strict=[Text.UTF8Encoding]::new($false,$true)
    $text=$strict.GetString($bytes)
    Need (-not$text.Contains([char]0)) 'Resource list contains NUL'
    $lines=@($text.Replace("`r`n","`n").TrimEnd([char]10).Split([char]10))
    Need ($lines.Count-gt0-and@($lines|Where-Object {$_-cnotmatch '^[A-Za-z0-9_]+\.tif$'}).Count-eq0) 'Only explicit texture resource names are supported by this restoration kind'
    Need (@($lines|Sort-Object -Unique).Count-eq$lines.Count) 'Resource list names are repeated'
    return ,$lines
}
function Tpf-DependencyFormat($tpf,$texture) {
    Need ($tpf.Platform-eq[SoulsFormats.TPF+TPFPlatform]::PC-and$texture.Platform-eq$tpf.Platform) 'Declared texture dependency must be a PC TPF texture'
    $dds=[SoulsFormats.DDS]::new([byte[]]$texture.Bytes)
    return [ordered]@{platform=[int]$tpf.Platform;textureFormat=[int]$texture.Format;textureType=[int]$texture.Type;ddsFormat=[int]$dds.GetDXGIFormat()}
}
function Test-InheritedResourceList($task,$binder,[byte[]]$after) {
    try{
        $spec=$task.spec;$restore=$spec.restoreMissingDependency
        Need ((Value $restore 'kind')-ceq'FFX_RESOURCE_LIST') 'Explicit FFX_RESOURCE_LIST restoration kind is required'
        Need (-not[string]::IsNullOrWhiteSpace((Value $spec 'beforeSha256'))) 'Restoration cannot convert an undeclared before state into ADD'
        $beforePath=Resolve-Reference $task $restore.beforePayload
        Need ((HashFile $beforePath)-ceq$spec.beforeSha256) 'Inherited source-before material hash differs'
        $beforeLines=Parse-TextureResourceList ([IO.File]::ReadAllBytes($beforePath))
        $afterLines=Parse-TextureResourceList $after
        $runtimeId=Value $restore 'parentRuntimeId'
        Need ($runtimeId-is[long]-or$runtimeId-is[int]) 'Parent FXR runtime ID must be an integer'
        Need ($runtimeId-ge0-and$runtimeId-le[int]::MaxValue) 'Invalid parent FXR runtime ID'
        $stem='f'+([int]$runtimeId).ToString('D9')
        Need ([IO.Path]::GetFileName(([string]$spec.memberName).Replace('\','/'))-ceq($stem+'.ffxreslist')) 'Resource-list name does not identify the declared parent runtime ID'
        Need ([IO.Path]::GetFileName(([string]$restore.parentMemberName).Replace('\','/'))-ceq($stem+'.fxr')) 'Parent member name does not identify its runtime ID'
        $parents=@($binder.Files|Where-Object Name -ceq $restore.parentMemberName)
        Need ($parents.Count-eq1) 'Missing or ambiguous exact composed parent FXR member'
        Need ((HashBytes $parents[0].Bytes)-ceq$restore.parentMemberSha256) 'Composed parent FXR bytes differ'
        $fxr=[SoulsFormats.FXR3]::Read($parents[0].Bytes)
        Need ($fxr.Id-eq$runtimeId) 'Parsed parent FXR runtime ID differs'
        $references=@($restore.references)
        Need ($references.Count-eq$afterLines.Count) 'Every parsed after resource requires one declared dependency'
        $verified=[Collections.Generic.List[object]]::new()
        for($index=0;$index-lt$afterLines.Count;$index++){
            $reference=$references[$index]
            Need ($reference.kind-ceq'TPF_TEXTURE'-and$reference.resource-ceq$afterLines[$index]) 'Declared texture reference list differs from exact parsed after names/order'
            Need ($reference.textureName-ceq[IO.Path]::GetFileNameWithoutExtension($afterLines[$index])) 'Texture identity differs from its resource name'
            $providers=@($binder.Files|Where-Object Name -ceq $reference.memberName)
            Need ($providers.Count-eq1) "Missing/ambiguous exact texture provider $($reference.resource)"
            Need (([string]$reference.memberName).EndsWith('.tpf',[StringComparison]::OrdinalIgnoreCase)) 'Texture provider has the wrong container kind'
            Need ([IO.Path]::GetFileNameWithoutExtension(([string]$reference.memberName).Replace('\','/'))-ceq$reference.textureName) 'Texture provider filename differs from the exact resource identity'
            $range=Value $reference 'storageSlotRange'
            if($range){Need ($providers[0].ID-ge$range.minimum-and$providers[0].ID-le$range.maximum) 'Texture provider storage identity is outside the declared range'}
            $textureContainer=[SoulsFormats.TPF]::Read($providers[0].Bytes)
            $textures=@($textureContainer.Textures|Where-Object Name -ceq $reference.textureName)
            Need ($textures.Count-eq1) "Missing/ambiguous exact internal texture $($reference.textureName)"
            $format=Tpf-DependencyFormat $textureContainer $textures[0]
            foreach($field in @('platform','textureFormat','textureType','ddsFormat')){$expected=Value $reference.format $field;Need (($expected-is[int]-or$expected-is[long])-and$format[$field]-eq$expected) "Texture dependency format differs at $($reference.resource)/$field"}
            $hash=HashBytes $providers[0].Bytes
            if($reference.contentPolicy-ceq'EXACT_MEMBER_SHA256'){Need ($hash-ceq$reference.memberSha256) 'Declared private texture provider bytes differ'}
            else{Need ($reference.contentPolicy-ceq'TARGET_FORMAT_COMPATIBLE') 'A texture dependency content policy must be explicit'}
            $verified.Add(@{resource=$reference.resource;memberName=$providers[0].Name;memberId=$providers[0].ID;memberSha256=$hash;textureName=$textures[0].Name;format=$format;contentPolicy=$reference.contentPolicy})
        }
        return @{ok=$true;proof=@{beforePayloadSha256=$spec.beforeSha256;beforeResources=$beforeLines;afterResources=$afterLines;parentMemberName=$parents[0].Name;parentMemberId=$parents[0].ID;parentRuntimeId=$fxr.Id;parentMemberSha256=$restore.parentMemberSha256;references=@($verified)}}
    }catch{return @{ok=$false;details=$_.Exception.Message}}
}
