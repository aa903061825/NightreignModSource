# Narrow complete-file storage-order proofs. The caller must already compare the
# full Binder header and the complete (ID, name, flags, payload) member multiset.
# These functions never edit a Binder or waive a content/identity difference.
function Get-UniqueBinderLeaves($binder, [string[]]$onlyLeaves=@()) {
    $full=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    $leaves=[Collections.Generic.Dictionary[string,object]]::new([StringComparer]::OrdinalIgnoreCase)
    foreach($m in $binder.Files){
        $name=([string]$m.Name).Replace('\','/')
        $leaf=[IO.Path]::GetFileName($name)
        if($onlyLeaves.Count-gt0-and$leaf-notin$onlyLeaves){continue}
        if(-not $full.Add($name)){throw 'Ambiguous normalized Binder path'}
        if($leaves.ContainsKey($leaf)){throw 'Ambiguous Binder leaf name'}
        $leaves.Add($leaf,$m)
    }
    return ,$leaves
}
function Get-LayoutLookupSequences($binder) {
    [void](Get-UniqueBinderLeaves $binder)
    $ids=[Collections.Generic.Dictionary[string,object]]::new([StringComparer]::Ordinal)
    $keys=[Collections.Generic.Dictionary[string,object]]::new([StringComparer]::Ordinal)
    $atlases=[Collections.Generic.Dictionary[string,object]]::new([StringComparer]::Ordinal)
    foreach($m in $binder.Files){
        if(-not ([string]$m.Name).EndsWith('.layout',[StringComparison]::OrdinalIgnoreCase)){throw 'Mixed layout Binder'}
        $idKey=[string]$m.ID
        if(-not$ids.ContainsKey($idKey)){$ids.Add($idKey,[Collections.Generic.List[string]]::new())}
        $ids[$idKey].Add([string]$m.Name)
        $doc=[Xml.XmlDocument]::new();$doc.XmlResolver=$null
        $settings=[Xml.XmlReaderSettings]::new();$settings.DtdProcessing=[Xml.DtdProcessing]::Prohibit;$settings.XmlResolver=$null
        $stream=[IO.MemoryStream]::new([byte[]]$m.Bytes,$false)
        $reader=[Xml.XmlReader]::Create($stream,$settings)
        try{$doc.Load($reader)}finally{$reader.Dispose();$stream.Dispose()}
        $root=$doc.DocumentElement
        if($root.PSBase.Name-cne'TextureAtlas'-or $root.NamespaceURI){throw 'Unknown layout root semantics'}
        $image=$root.GetAttribute('imagePath');if(-not $image){throw 'Layout lacks imagePath'}
        $attrs=@($root.Attributes|Sort-Object Name|ForEach-Object {@($_.Name,$_.Value)})
        $atlasIdentity=ConvertTo-Json -InputObject @($m.Name,[int]$m.ID,$attrs) -Depth 20 -Compress
        if(-not $atlases.ContainsKey($image)){$atlases.Add($image,[Collections.Generic.List[string]]::new())}
        $atlases[$image].Add($atlasIdentity)
        foreach($node in $root.ChildNodes){
            if($node.NodeType-in@([Xml.XmlNodeType]::Whitespace,[Xml.XmlNodeType]::SignificantWhitespace,[Xml.XmlNodeType]::Comment)){continue}
            if($node.NodeType-ne[Xml.XmlNodeType]::Element-or $node.PSBase.Name-cne'SubTexture'-or $node.NamespaceURI-or $node.HasChildNodes){throw 'Unknown layout child semantics'}
            $key=$node.GetAttribute('name');if(-not $key){throw 'Unnamed SubTexture'}
            $value=ConvertTo-Json -InputObject @($m.Name,[int]$m.ID,$attrs,(Canonical-Xml $node)) -Depth 30 -Compress
            if(-not $keys.ContainsKey($key)){$keys.Add($key,[Collections.Generic.List[string]]::new())}
            $keys[$key].Add($value)
        }
    }
    return @{keys=$keys;atlases=$atlases;ids=$ids}
}
function Test-LayoutOrderEquivalence($leftBinder,$rightBinder) {
    $a=Get-LayoutLookupSequences $leftBinder;$b=Get-LayoutLookupSequences $rightBinder
    $duplicates=0
    foreach($category in @('keys','atlases','ids')){
        if($a[$category].Count-ne$b[$category].Count){throw 'Layout lookup key set differs'}
        foreach($key in $a[$category].Keys){
            if(-not$b[$category].ContainsKey($key)){throw 'Layout lookup key disappeared'}
            # Preserve the entire declaration sequence for every duplicate key,
            # rather than guessing whether the engine uses first or last wins.
            $x=ConvertTo-Json -InputObject @($a[$category][$key].ToArray()) -Compress
            $y=ConvertTo-Json -InputObject @($b[$category][$key].ToArray()) -Compress
            if($x-cne$y){throw "Layout lookup precedence differs: $category/$key"}
            if($category-eq'keys'-and$a[$category][$key].Count-gt1){$duplicates++}
        }
    }
    return @{equal=$true;verification='COMPLETE_LAYOUT_MEMBER_IDENTITIES_AND_PER_KEY_DECLARATION_SEQUENCES';subTextureKeys=$a.keys.Count;duplicateSubTextureKeys=$duplicates;atlasKeys=$a.atlases.Count}
}
function Test-ResourceListTieOrderEquivalence($leftBinder,$rightBinder,$allowed) {
    if($leftBinder.Extended-ne4-or$rightBinder.Extended-ne4){throw 'Name-indexed BND4 required'}
    $a=@($leftBinder.Files|Where-Object Name -CNotIn $allowed)
    $b=@($rightBinder.Files|Where-Object Name -CNotIn $allowed)
    if($a.Count-ne$b.Count){throw 'Remaining Binder member counts differ'}
    $changedIds=[Collections.Generic.HashSet[int]]::new()
    for($i=0;$i-lt$a.Count;$i++){
        if($a[$i].ID-ne$b[$i].ID){throw 'Non-owned resource ID ordering changed'}
        if($a[$i].Name-cne$b[$i].Name){[void]$changedIds.Add([int]$a[$i].ID)}
    }
    if($changedIds.Count-eq0){throw 'No resource-list-only tie to explain'}
    $scope=@($a|Where-Object ID -In @($changedIds)|ForEach-Object { $leaf=[IO.Path]::GetFileName(([string]$_.Name).Replace('\','/'));$leaf;$leaf.Replace('.ffxreslist','.fxr') })
    $aLeaves=Get-UniqueBinderLeaves $leftBinder $scope;$bLeaves=Get-UniqueBinderLeaves $rightBinder $scope
    $groups=@()
    foreach($id in $changedIds){
        $members=@($a|Where-Object ID -eq $id)
        foreach($m in $members){
            $leaf=[IO.Path]::GetFileName(([string]$m.Name).Replace('\','/'))
            if($leaf-cnotmatch '^f[0-9]{9}\.ffxreslist$'){throw 'Order change includes a non-ResourceList member'}
            $fxrLeaf=$leaf.Replace('.ffxreslist','.fxr')
            if(-not$aLeaves.ContainsKey($fxrLeaf)-or-not$bLeaves.ContainsKey($fxrLeaf)){throw 'ResourceList lacks a unique paired FXR filename'}
            if($aLeaves[$fxrLeaf].ID+400000-ne$id-or$bLeaves[$fxrLeaf].ID+400000-ne$id){throw 'FXR/ResourceList storage band pairing differs'}
            if((HashBytes $aLeaves[$fxrLeaf].Bytes)-cne(HashBytes $bLeaves[$fxrLeaf].Bytes)){throw 'Paired FXR content differs'}
        }
        $groups+=@{memberId=$id;members=@($members|ForEach-Object Name);pairedFxrMemberId=($id-400000)}
    }
    return @{equal=$true;verification='NAME_INDEXED_RESOURCELIST_TIES_WITH_EXACT_FXR_PAIRS';groups=$groups;idSequenceUnchanged=$true}
}

# This proof is explicitly for filename-indexed FXR/ResourceList lookup. It does
# not claim that arbitrary duplicate Binder IDs, other file kinds, or changed
# payloads are interchangeable. Each pair retains both full names and flags,
# ID bands, bytes, and the complete remaining ID sequence.
function Test-SfxFilenameTieOrderEquivalence($leftBinder,$rightBinder,$allowed) {
    if($leftBinder.Extended-ne4-or$rightBinder.Extended-ne4){throw 'Name-indexed BND4 required'}
    $a=@($leftBinder.Files|Where-Object Name -CNotIn $allowed)
    $b=@($rightBinder.Files|Where-Object Name -CNotIn $allowed)
    if($a.Count-ne$b.Count){throw 'Remaining Binder member counts differ'}
    $am=[Collections.Generic.Dictionary[string,object]]::new([StringComparer]::Ordinal)
    $bm=[Collections.Generic.Dictionary[string,object]]::new([StringComparer]::Ordinal)
    foreach($m in $a){$key="$($m.ID)|$($m.Name)";if($am.ContainsKey($key)){throw 'Duplicate before member identity'};$am.Add($key,$m)}
    foreach($m in $b){$key="$($m.ID)|$($m.Name)";if($bm.ContainsKey($key)){throw 'Duplicate after member identity'};$bm.Add($key,$m)}
    foreach($key in $am.Keys){
        if(-not$bm.ContainsKey($key)){throw 'Existing member identity changed'}
        if($am[$key].Flags-ne$bm[$key].Flags-or(HashBytes $am[$key].Bytes)-cne(HashBytes $bm[$key].Bytes)){throw 'Existing member flags or content changed'}
    }
    $changedIds=[Collections.Generic.HashSet[int]]::new()
    for($i=0;$i-lt$a.Count;$i++){
        if($a[$i].ID-ne$b[$i].ID){throw 'Non-owned resource ID ordering changed'}
        if($a[$i].Name-cne$b[$i].Name){[void]$changedIds.Add([int]$a[$i].ID)}
    }
    if($changedIds.Count-eq0){throw 'No same-ID SFX filename tie to explain'}
    $scope=[Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach($m in $a|Where-Object ID -In @($changedIds)){
        $leaf=[IO.Path]::GetFileName(([string]$m.Name).Replace('\','/'))
        if($leaf-cnotmatch '^f[0-9]{9}\.(fxr|ffxreslist)$'){throw 'Order change includes a non-FXR/ResourceList member'}
        [void]$scope.Add($leaf);[void]$scope.Add([IO.Path]::GetFileNameWithoutExtension($leaf)+'.fxr');[void]$scope.Add([IO.Path]::GetFileNameWithoutExtension($leaf)+'.ffxreslist')
    }
    $al=Get-UniqueBinderLeaves $leftBinder @($scope);$bl=Get-UniqueBinderLeaves $rightBinder @($scope)
    $pairs=@()
    foreach($leaf in @($scope|Where-Object {$_ -cmatch '\.fxr$'}|Sort-Object)){
        $res=$leaf.Replace('.fxr','.ffxreslist')
        foreach($lookup in @($al,$bl)){
            if(-not$lookup.ContainsKey($leaf)-or-not$lookup.ContainsKey($res)){throw 'SFX filename lacks a unique paired FXR/ResourceList'}
            if($lookup[$leaf].ID+400000-ne$lookup[$res].ID){throw 'FXR/ResourceList storage band pairing differs'}
        }
        foreach($name in @($leaf,$res)){
            if($al[$name].ID-ne$bl[$name].ID-or$al[$name].Name-cne$bl[$name].Name-or$al[$name].Flags-ne$bl[$name].Flags-or(HashBytes $al[$name].Bytes)-cne(HashBytes $bl[$name].Bytes)){throw 'Paired filename lookup value differs'}
        }
        $pairs+=@{fxrName=$al[$leaf].Name;resourceListName=$al[$res].Name;fxrMemberId=[int]$al[$leaf].ID;resourceListMemberId=[int]$al[$res].ID;fxrSha256=(HashBytes $al[$leaf].Bytes);resourceListSha256=(HashBytes $al[$res].Bytes)}
    }
    return @{equal=$true;verification='COMPLETE_NAME_INDEXED_FXR_RESOURCELIST_TIES_WITH_EXACT_PAIRS';lookupSemantics='UNIQUE_FULL_FILENAME_AND_PAIRED_RESOURCELIST';idOnlyLookupEquivalenceClaimed=$false;groups=@($changedIds|Sort-Object);pairs=$pairs;idSequenceUnchanged=$true;unchangedExistingMembers=$a.Count}
}
