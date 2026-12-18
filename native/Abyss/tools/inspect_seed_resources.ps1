param([Parameter(Mandatory)][string]$ItemPath,[Parameter(Mandatory)][string]$IconPath,[Parameter(Mandatory)][string]$ReportPath,[int]$IconId=431,[int]$GoodsId=10102,[string]$BeforeItemPath)
$ErrorActionPreference='Stop'
[void][Runtime.InteropServices.NativeLibrary]::Load((Join-Path $env:ABYSS_GAME 'oo2core_9_win64.dll'))
Add-Type -Path $env:ABYSS_SOULSFORMATS
$item=[SoulsFormats.BND4]::Read($ItemPath)
$audit=$null
if($BeforeItemPath){
    $before=[SoulsFormats.BND4]::Read($BeforeItemPath)
    if($before.Files.Count-ne$item.Files.Count){throw 'FMG binder member count changed'}
    $changed=@()
    for($i=0;$i-lt$item.Files.Count;$i++){
        $old=$before.Files[$i];$new=$item.Files[$i]
        if($old.ID-ne$new.ID-or$old.Name-cne$new.Name-or$old.Flags-ne$new.Flags){throw 'FMG binder member identity changed'}
        $a=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($old.Bytes))
        $b=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($new.Bytes))
        if($a-ceq$b){continue}
        if([IO.Path]::GetFileName($new.Name)-notmatch '^Goods(Name|Info|Caption)(?:_dlc\d+)?\.fmg$'){throw 'Unrelated FMG member changed'}
        $oldFmg=[SoulsFormats.FMG]::Read($old.Bytes);$newFmg=[SoulsFormats.FMG]::Read($new.Bytes)
        if($oldFmg.Version-ne$newFmg.Version-or$oldFmg.BigEndian-ne$newFmg.BigEndian){throw 'FMG serialization identity changed'}
        if(@($oldFmg.Entries|Where-Object ID -eq $GoodsId).Count){throw 'Reserved new FMG entry already exists in prior binder'}
        $oldRows=@($oldFmg.Entries|ForEach-Object {@{id=$_.ID;text=$_.Text}})|ConvertTo-Json -Compress -Depth 5
        $newRows=@($newFmg.Entries|Where-Object ID -ne $GoodsId|ForEach-Object {@{id=$_.ID;text=$_.Text}})|ConvertTo-Json -Compress -Depth 5
        if($oldRows-cne$newRows-or$newFmg.Entries.Count-ne$oldFmg.Entries.Count+1){throw 'An existing FMG entry or its order changed'}
        $changed+=@{memberId=$new.ID;memberName=$new.Name;addedId=$GoodsId;existingEntriesUnchanged=$true}
    }
    if($changed.Count-ne6){throw 'Expected exactly six new Goods text consumers'}
    $audit=@{status='PASS';beforeItemPath=$BeforeItemPath;existingEntriesUnchanged=$true;unchangedBinderMembers=$item.Files.Count-$changed.Count;changedMembers=$changed}
}
$members=@(foreach($member in $item.Files){
    if([IO.Path]::GetFileName($member.Name)-match '^Goods(Name|Info|Caption)(?:_dlc\d+)?\.fmg$'){
        $fmg=[SoulsFormats.FMG]::Read($member.Bytes)
        @{memberId=$member.ID;memberName=$member.Name;entries=@($fmg.Entries|Where-Object ID -eq $GoodsId|ForEach-Object {@{id=$_.ID;text=$_.Text}})}
    }
})
$icons=[SoulsFormats.BND4]::Read($IconPath)
$layouts=@(foreach($member in $icons.Files){
    if($member.Name.EndsWith('.layout')){
        $layout=[Text.Encoding]::UTF8.GetString($member.Bytes)
        foreach($match in [regex]::Matches($layout,'<SubTexture\b[^>]*\bname="MENU_ItemIcon_0*'+$IconId+'\.png"[^>]*/?>')){
            @{memberId=$member.ID;memberName=$member.Name;contentSha256=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes($match.Value))).ToLowerInvariant();layoutNode=$match.Value}
        }
    }
})
$result=@{status='PASS';itemPath=$ItemPath;iconPath=$IconPath;goodsId=$GoodsId;iconId=$IconId;members=$members;icons=$layouts;semanticAudit=$audit}
[IO.Directory]::CreateDirectory((Split-Path $ReportPath -Parent))|Out-Null
[IO.File]::WriteAllText($ReportPath,($result|ConvertTo-Json -Depth 8),[Text.UTF8Encoding]::new($false))
$result|ConvertTo-Json -Depth 8 -Compress
