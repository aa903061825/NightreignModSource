# An occupied ID with no matching name is ambiguous: a surviving sibling or an
# unexpected rename. Only accept siblings proven by this component's frozen base.
# Resolve once per physical batch/component, and keep just the removal IDs.
function Get-RemovalBaseMembers($task,$cache){
    $root=[string](Value $task 'componentRoot')
    if(-not $root){return}
    if(-not $cache.ContainsKey($root)){
        $index=@{};$cache[$root]=$index
        $manifest=Join-Path $root 'component.json'
        if(-not [IO.File]::Exists($manifest)){return}
        $lookup=@'
import sys
from pathlib import Path
sys.path.insert(0, sys.argv[1])
from semantic_compose import effective_file, read_json
from source_base import resolve_source_base
project = Path(sys.argv[2])
base = read_json(Path(sys.argv[3])).get('sourceAuthority', {}).get('sourceBase')
if base:
    source = resolve_source_base(project, frozen=base)
    path = effective_file(project, source.get('packageRoot') or source['path'], sys.argv[4])
    if path:
        print(path)
'@
        $path=& py -3 -B -X utf8 -c $lookup $PSScriptRoot $request.projectRoot $manifest $request.physicalPath
        if($LASTEXITCODE -ne 0 -or -not $path){return}
        foreach($t in $request.tasks){
            if($t.kind -eq 'BINDER_MEMBER_REMOVE'){$index[[int]$t.spec.memberId]=@()}
        }
        $reader=[SoulsFormats.BND4Reader]::Read($path)
        try{
            foreach($header in $reader.Files){
                if($index.ContainsKey($header.ID)){
                    $index[$header.ID]+=@{name=$header.Name;flags=[int]$header.Flags;sha256=(HashBytes $reader.ReadFile($header))}
                }
            }
        }finally{$reader.Dispose()}
    }
    return $cache[$root][[int]$task.spec.memberId]
}

function Test-RemovedWithSiblings($task,$names,$remaining,$cache){
    $base=@(Get-RemovalBaseMembers $task $cache)
    $deleted=@($base | Where-Object {$_.name -cin $names})
    if($deleted.Count -ne 1 -or $deleted[0].sha256 -cne $task.spec.beforeSha256){return $false}
    $flags=Value $task.spec 'beforeFlags'
    if($null -ne $flags -and $deleted[0].flags -ne $flags){return $false}
    if($base.Count -ne $remaining.Count+1){return $false}
    # Compare as a multiset so an extra copy cannot stand in for a missing sibling.
    $peers=[Collections.Generic.List[object]]::new()
    foreach($m in $base){if($m.name -cnotin $names){$peers.Add($m)}}
    foreach($m in $remaining){
        $hash=HashBytes $m.Bytes
        $peer=$peers | Where-Object {$_.name -ceq $m.Name -and $_.flags -eq [int]$m.Flags -and $_.sha256 -ceq $hash} | Select-Object -First 1
        if(-not $peer){return $false}
        [void]$peers.Remove($peer)
    }
    return $peers.Count -eq 0
}

function Apply-Binders {
    Binder-Library
    $containerTasks=@($request.tasks|Where-Object kind -eq 'BINDER_CONTAINER')
    $split=Value $request.tasks[0].spec 'bxfPair'
    if($split){
        foreach($task in $request.tasks){Need ($task.kind-ceq'BINDER_MEMBER'-and(Json $task.spec.bxfPair)-ceq(Json $split)) 'Inconsistent split Binder recipe'}
        $headerPath=[string](Value $request.effectiveInputFiles $split.header)
        $dataPath=[string](Value $request.effectiveInputFiles $split.data)
        Need ([IO.File]::Exists($headerPath)-and[IO.File]::Exists($dataPath)) 'Missing effective BXF4 pair'
        $binder=[SoulsFormats.BXF4]::Read($headerPath,$dataPath)
    }
    elseif([IO.File]::Exists($request.targetFile)){$binder=[SoulsFormats.BND4]::Read($request.targetFile)}
    else{
        Need ($containerTasks.Count-eq1) 'A missing Binder needs one explicit header-only container declaration'
        $containerTask=$containerTasks[0];$containerSpec=$containerTask.spec
        Need ($containerSpec.sourceUse-ceq'HEADER_ONLY'-and$containerSpec.onExisting-ceq'PRESERVE') 'Invalid Binder creation policy'
        $containerTemplate=Resolve-Reference $containerTask $containerSpec.containerTemplate
        Need ((HashFile $containerTemplate)-ceq$containerSpec.templateSha256) 'Binder header source identity differs'
        $binder=[SoulsFormats.BND4]::Read($containerTemplate)
        $binder.Files.Clear()
        $script:applied++
        $script:resolutions.Add(@{componentId=$containerTask.componentId;resolution='MISSING_BINDER_CREATED_FROM_DECLARED_HEADER_ONLY';template=$containerTemplate;templateSha256=$containerSpec.templateSha256;sourceMembersCopied=0})
    }
    $byId=@{};$byName=[Collections.Generic.Dictionary[string,object]]::new([StringComparer]::Ordinal);$baselineMultiplicity=@{}
    $usedIds=[Collections.Generic.HashSet[int]]::new()
    foreach($existing in $binder.Files){
        $existingId=[int]$existing.ID;$existingName=[string]$existing.Name
        if(-not$byId.ContainsKey($existingId)){$byId[$existingId]=[Collections.Generic.List[object]]::new()}
        if(-not$byName.ContainsKey($existingName)){$byName[$existingName]=[Collections.Generic.List[object]]::new()}
        $byId[$existingId].Add($existing);$byName[$existingName].Add($existing);[void]$usedIds.Add($existingId)
    }
    foreach($idKey in $byId.Keys){$baselineMultiplicity[$idKey]=$byId[$idKey].Count}
    $structured=@{}; $changed=[Collections.Generic.HashSet[int]]::new()
    $removalBases=@{}
    $fxrIndex=$null
    $normalizedTasks=[Collections.Generic.List[object]]::new()
    foreach($task in $request.tasks){
        if($task.kind-eq'BINDER_CONTAINER'){Need ($task.spec.sourceUse-ceq'HEADER_ONLY'-and$task.spec.onExisting-ceq'PRESERVE') 'Invalid Binder container policy';continue}
        if($task.kind -ne 'FMG_IMPORT_ROWS'){$normalizedTasks.Add($task);continue}
            . Expand-FmgRows

    }
    $relocations=Apply-BinderStorageRelocations $binder $normalizedTasks $byId $byName $usedIds $changed
    $reservedExactIds=[Collections.Generic.HashSet[int]]::new()
    foreach($task in $normalizedTasks){if([bool](Value $task.spec 'requireExactId' $true)){[void]$reservedExactIds.Add([int]$task.spec.memberId)}}
    # Restoration guards inspect the completed material graph, independent of recipe order.
    $orderedTasks=@($normalizedTasks|Where-Object {-not(Value $_.spec 'restoreMissingDependency')})+@($normalizedTasks|Where-Object {Value $_.spec 'restoreMissingDependency'})
    foreach($task in $orderedTasks){
        if($relocations.blockedTasks.Contains($task)){continue}
        $spec=$task.spec;$id=[int]$spec.memberId;$unit="member/$id/$($spec.memberName)"
        $restore=Value $spec 'restoreMissingDependency';$restorationProof=$null
        if($restore){foreach($entry in $structured.Values){if($entry.kind-eq'BINDER_TPF_TEXTURE_RENAME'-and$changed.Contains([int]$entry.member.ID)){Sync-StructuredTpf $entry}}}
        $slotRange=Value $spec 'storageSlotRange';$slotMinimum=0;$slotMaximum=[int]::MaxValue
        if($slotRange){
            $slotMinimum=Value $slotRange 'minimum';$slotMaximum=Value $slotRange 'maximum'
            if(($slotMinimum-isnot[int]-and$slotMinimum-isnot[long])-or($slotMaximum-isnot[int]-and$slotMaximum-isnot[long])-or$slotMinimum-lt0-or$slotMaximum-gt[int]::MaxValue-or$slotMinimum-gt$slotMaximum){Conflict $task $unit 'valid declared integer storageSlotRange' $slotRange $null 'INVALID_BINDER_STORAGE_SLOT_RANGE';continue}
        }
        $exactId=[bool](Value $spec 'requireExactId' $true)
        $fxrIdentity=$null;$payloadRecord=$null
        $isFxr=$task.kind-eq'BINDER_MEMBER'-and([string]$request.physicalPath).Replace('\','/').StartsWith('sfx/',[StringComparison]::OrdinalIgnoreCase)-and([string]$spec.memberName).EndsWith('.fxr',[StringComparison]::OrdinalIgnoreCase)
        if($isFxr){
            $payloadRecord=Binder-Payload $task
            if($null-eq$fxrIndex){$fxrIndex=New-FxrIndex $binder}
            $fxrIdentity=Resolve-FxrRuntime $fxrIndex $task $payloadRecord
            if(-not$fxrIdentity.ok){Conflict $task $unit 'typed FXR filename/runtime identity' $fxrIdentity.details $spec.acceptedSha256 'FXR_RUNTIME_IDENTITY_GUARD_REJECTED';continue}
            $runtimeMembers=@($fxrIdentity.members)
            if($runtimeMembers.Count){
                if($exactId-and@($runtimeMembers|Where-Object ID -ne $id).Count){Conflict $task $unit $id @($runtimeMembers|ForEach-Object ID) $spec.acceptedSha256 'EXACT_FXR_SLOT_CONTRACT_CONFLICT';continue}
                if($slotRange-and@($runtimeMembers|Where-Object {$_.ID-lt$slotMinimum-or$_.ID-gt$slotMaximum}).Count){Conflict $task $unit $slotRange @($runtimeMembers|ForEach-Object ID) $spec.acceptedSha256 'EXISTING_NAMED_MEMBER_OUTSIDE_STORAGE_SLOT_RANGE';continue}
                # Same bytes, but the request also corrects the storage flags (beforeFlags): leave that to Apply-BinderMember. Otherwise this
                # counted as reused and PASSed with 69 of 148 flags unchanged.
                $flagsPending=$null-ne(Value $spec 'beforeFlags')-and@($runtimeMembers|Where-Object {[int]$_.Flags-ne[int](Value $spec 'memberFlags' -1)}).Count
                if(-not$flagsPending-and@($runtimeMembers|Where-Object {(HashBytes $_.Bytes)-cne$spec.acceptedSha256}).Count-eq0){
                    $script:reused++;$script:resolutions.Add(@{componentId=$task.componentId;unit=$unit;resolution='IDENTICAL_FXR_RUNTIME_DEFINITION_REUSED';runtimeId=$fxrIdentity.runtimeId;leaf=$fxrIdentity.leaf;members=@($runtimeMembers|ForEach-Object {@{id=$_.ID;name=$_.Name;sha256=(HashBytes $_.Bytes)}})});continue
                }
                if($runtimeMembers.Count-ne1){Conflict $task $unit 'one writable runtime definition' @($runtimeMembers|ForEach-Object {@{id=$_.ID;name=$_.Name;sha256=(HashBytes $_.Bytes)}}) $spec.acceptedSha256 'AMBIGUOUS_TOUCHED_FXR_RUNTIME_DEFINITIONS';continue}
            }
        }
        $matches=@(if($exactId){if($byId.ContainsKey($id)){$byId[$id]}}else{if($byName.ContainsKey([string]$spec.memberName)){$byName[[string]$spec.memberName]}})
        if($fxrIdentity-and$fxrIdentity.members.Count){$matches=@($fxrIdentity.members)}
        if(-not$exactId -and $matches.Count -eq 0 -and (Value $spec 'beforeName') -and $byName.ContainsKey([string]$spec.beforeName)){$matches=@($byName[[string]$spec.beforeName])}
        if($exactId -and $task.kind -eq 'BINDER_MEMBER_REMOVE'){
            $names=@($spec.memberName)
            if(Value $spec 'beforeName'){$names+=$spec.beforeName}
            $named=@($matches | Where-Object {$_.Name -cin $names})
            if($matches.Count -and -not $named.Count -and -not (Test-RemovedWithSiblings $task $names $matches $removalBases)){
                $actual=@($matches | ForEach-Object {@{memberId=$_.ID;memberName=$_.Name;sha256=(HashBytes $_.Bytes)}})
                Conflict $task $unit @{memberId=$id;memberName=$spec.memberName;sha256=$spec.beforeSha256} $actual $null 'BINDER_MEMBER_REMOVE_PREIMAGE_CONFLICT';continue
            }
            $matches=$named
        }elseif($exactId-and$matches.Count -gt 1){
            $named=@($matches|Where-Object Name -ceq $spec.memberName)
            if($named.Count -eq 0-and(Value $spec 'beforeName')){$named=@($matches|Where-Object Name -ceq $spec.beforeName)}
            if($named.Count -eq 1){$matches=$named}
        }
        if($matches.Count-gt 1){Conflict $task $unit 'one member' $matches.Count $null 'AMBIGUOUS_MEMBER_ID';continue}
        $member=if($matches.Count){$matches[0]}else{$null}
        if($task.kind-eq'BINDER_MEMBER_REMOVE'){
            if(-not$exactId){Conflict $task $unit 'requireExactId=true' $exactId $null 'BINDER_MEMBER_REMOVE_REQUIRES_EXACT_ID';continue}
            if($null-eq$member){
                $script:reused++;$script:resolutions.Add(@{componentId=$task.componentId;unit=$unit;resolution='DECLARED_BINDER_MEMBER_ALREADY_ABSENT';memberId=$id;memberName=$spec.memberName});continue
            }
            $beforeName=$member.Name
            $current=HashBytes $member.Bytes
            $beforeHash=[string](Value $spec 'beforeSha256')
            if($current-cne$beforeHash){
                Conflict $task $unit @{memberId=$id;memberName=$beforeName;sha256=$beforeHash} @{memberId=$member.ID;memberName=$member.Name;sha256=$current} $null 'BINDER_MEMBER_REMOVE_PREIMAGE_CONFLICT';continue
            }
            $beforeFlags=Value $spec 'beforeFlags'
            if($null-ne$beforeFlags-and[int]$member.Flags-ne[int]$beforeFlags){Conflict $task $unit $beforeFlags ([int]$member.Flags) $null 'BINDER_MEMBER_REMOVE_FLAGS_CONFLICT';continue}
            [void]$binder.Files.Remove($member)
            [void]$byId[$id].Remove($member)
            [void]$byName[[string]$member.Name].Remove($member)
            [void]$changed.Add($id)
            $script:applied++
            $script:resolutions.Add(@{componentId=$task.componentId;unit=$unit;resolution='EXACT_BINDER_MEMBER_REMOVED';memberId=$id;memberName=$beforeName;beforeSha256=$beforeHash})
            continue
        }
        if($slotRange-and$null-ne$member-and($member.ID-lt$slotMinimum-or$member.ID-gt$slotMaximum)){Conflict $task $unit $slotRange $member.ID $spec.memberName 'EXISTING_NAMED_MEMBER_OUTSIDE_STORAGE_SLOT_RANGE';continue}
        if($slotRange-and$null-eq$member-and($id-lt$slotMinimum-or$id-gt$slotMaximum)){Conflict $task $unit $slotRange $id $spec.memberName 'REQUESTED_MEMBER_OUTSIDE_STORAGE_SLOT_RANGE';continue}
        if(-not$exactId){
            if($null-ne$member){$id=[int]$member.ID}
            else{while(($usedIds.Contains($id)-or$reservedExactIds.Contains($id))-and$id-lt$slotMaximum){$id++};if($usedIds.Contains($id)-or$reservedExactIds.Contains($id)){Conflict $task $unit $slotRange 'no free slot' $spec.memberName 'BINDER_STORAGE_SLOT_RANGE_EXHAUSTED';continue}}
            if($id -ne [int]$spec.memberId){$script:slotRemaps.Add(@{componentId=$task.componentId;name=$spec.memberName;requestedId=$spec.memberId;actualId=$id;scope=(Value $spec 'memberIdentity' 'DECLARED_NONEXACT_BINDER_SLOT')})}
        }
        if($task.kind-eq'BINDER_MEMBER'){
            . Apply-BinderMember

        }
        $create=if($task.kind-eq'TAE_ACTIONS'){Value $spec 'createMember'}else{$null}
        if($create){
            . Initialize-TaeMember

        }
        if($null-eq $member-or$member.Name-cne $spec.memberName){Conflict $task $unit 'existing structured member' $null $null 'MISSING_STRUCTURED_MEMBER';continue}
        $key="$id|$($spec.memberName)|$($task.kind)"
        if(-not$structured.ContainsKey($key)){
            $value=switch($task.kind){
                'FMG_ROWS' {[SoulsFormats.FMG]::Read($member.Bytes)}
                'LAYOUT_NODES' {[xml]$utf8.GetString($member.Bytes)}
                'TAE_ACTIONS' {[SoulsFormats.TAE]::Read($member.Bytes)}
                'BINDER_TPF_TEXTURE_RENAME' {,([SoulsFormats.TPF]::Read($member.Bytes))}
                'TPF_MEMBER_FIELDS' {,([SoulsFormats.TPF]::Read($member.Bytes))}
                'FLVER_DUMMIES' {,([SoulsFormats.FLVER2]::Read($member.Bytes))}
                default {throw "Unsupported binder semantic kind $($task.kind)"}
            }
            $structured[$key]=@{object=$value;member=$member;kind=$task.kind}
        }
        $object=$structured[$key].object
        if($task.kind-eq'BINDER_TPF_TEXTURE_RENAME'){
            Apply-TpfRenames $task $structured[$key] $unit $changed $id
        }elseif($task.kind-eq'TPF_MEMBER_FIELDS'){
            Apply-TpfMemberFields $task $structured[$key] $unit $changed $id
        }elseif($task.kind-eq'FLVER_DUMMIES'){
            Apply-FlverDummies $task $structured[$key] $unit $changed $id
        }elseif($task.kind-eq'FMG_ROWS'){
            . Apply-FmgRows

        }elseif($task.kind-eq'LAYOUT_NODES'){
            . Apply-LayoutNodes

        }elseif($task.kind-eq'TAE_ACTIONS'){
            . Apply-TaeActions

        }
    }
    Apply-DeclaredSfxTieOrders $binder
    if($request.inspectOnly-or$script:applied-eq 0){return}
    foreach($entry in $structured.Values){
        if(-not$changed.Contains([int]$entry.member.ID)){continue}
        $object=$entry.object
        if($entry.kind-eq'FMG_ROWS'){. Write-FmgMember}
        elseif($entry.kind-eq'TAE_ACTIONS'){. Write-TaeMember}
        elseif($entry.kind-in@('BINDER_TPF_TEXTURE_RENAME','TPF_MEMBER_FIELDS')){Sync-StructuredTpf $entry}
        elseif($entry.kind-eq'FLVER_DUMMIES'){Sync-StructuredFlver $entry}
        else{. Write-LayoutMember}
    }
    foreach($idKey in $byId.Keys){
        $allowed=if($baselineMultiplicity.ContainsKey($idKey)){[Math]::Max(1,$baselineMultiplicity[$idKey])}else{1}
        Need ($byId[$idKey].Count -le $allowed) "New duplicate binder ID introduced: $idKey"
    }
    $preserveOrder=@($request.tasks|Where-Object {Value $_.spec 'preserveMemberOrder' $false})
    Need ($preserveOrder.Count-eq0-or$preserveOrder.Count-eq$request.tasks.Count) 'Mixed Binder order policies'
    if($preserveOrder.Count-eq0){$ordered=@($binder.Files|Sort-Object ID -Stable);$binder.Files.Clear();foreach($member in $ordered){$binder.Files.Add($member)}}
    if($split){
        $headerOutput=Join-Path $request.workRoot 'paired-result.tpfbhd';$dataOutput=Join-Path $request.workRoot 'paired-result.tpfbdt'
        $binder.Write($headerOutput,$dataOutput)
        $check=[SoulsFormats.BXF4]::Read($headerOutput,$dataOutput)
        $selected=if($split.outputPart-ceq'header'){$headerOutput}else{$dataOutput}
        [IO.File]::Copy($selected,$request.outputFile,$true)
    }else{
        $binder.Write($request.outputFile)
        $check=[SoulsFormats.BND4]::Read($request.outputFile)
    }
    Need ($check.Files.Count-eq $binder.Files.Count) 'Binder output count changed'
    for($i=0;$i-lt $binder.Files.Count;$i++){Need ($check.Files[$i].ID-eq $binder.Files[$i].ID-and$check.Files[$i].Name-ceq $binder.Files[$i].Name-and(HashBytes $check.Files[$i].Bytes)-ceq(HashBytes $binder.Files[$i].Bytes)) "Binder readback differs at member $i"}
    # The paired-result pair is scratch: the selected part is already copied to outputFile and read back above.
    # Nothing reads it afterwards; each split owner used to leave a full .tpfbdt (459 MB for 00_solo_h) behind.
    if($split){Remove-Item -LiteralPath $headerOutput,$dataOutput -Force -ErrorAction SilentlyContinue}
    $script:wroteOutput=$true
}


# Optional exact order for pre-existing duplicate storage IDs. Members, IDs and bytes stay intact.
function Apply-DeclaredSfxTieOrders($binder){
    $seen=[Collections.Generic.HashSet[int]]::new()
    foreach($task in $request.tasks){
        $order=Value $task.spec 'tieOrder'
        if($null-eq$order){continue}
        Need ($request.physicalPath.Replace('\','/').StartsWith('sfx/')) 'SFX tie order requires an SFX binder'
        $id=[int]$order.memberId;Need ($seen.Add($id)) 'Duplicate tie-order owner'
        $before=@($order.before);$after=@($order.after);$members=@($order.members)
        Need ($before.Count-ge2-and$before.Count-eq$after.Count-and$before.Count-eq$members.Count) 'Tie-order cardinality differs'
        Need (@($before|Select-Object -Unique).Count-eq$before.Count-and@($after|Select-Object -Unique).Count-eq$after.Count) 'Tie-order names must be unique'
        Need ((($before|Sort-Object)-join "`n")-ceq(($after|Sort-Object)-join "`n")) 'Tie-order member set differs'
        $positions=@();$group=@();$byName=@{}
        for($i=0;$i-lt$binder.Files.Count;$i++){
            $m=$binder.Files[$i];if($m.ID-ne$id){continue};$positions+=@($i);$group+=@($m.Name);$byName[$m.Name]=$m
        }
        Need ($group.Count-eq$before.Count-and$byName.Count-eq$before.Count) 'Tie-order actual member group differs'
        foreach($m in $members){
            Need ($byName.ContainsKey([string]$m.name)) 'Tie-order expected member missing'
            Need ((HashBytes $byName[[string]$m.name].Bytes)-ceq$m.sha256) 'Tie-order payload hash mismatch'
        }
        if(($group-join "`n")-ceq($after-join "`n")){$script:reused++;continue}
        Need (($group-join "`n")-ceq($before-join "`n")) 'Tie-order source order mismatch'
        $script:applied++
        if(-not$request.inspectOnly){for($i=0;$i-lt$positions.Count;$i++){$binder.Files[$positions[$i]]=$byName[[string]$after[$i]]}}
    }
}
