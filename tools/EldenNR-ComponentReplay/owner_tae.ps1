# Legacy fingerprints remain byte-for-byte compatible. New captures can opt
# into the complete ordered group table and exact event-to-group references.
function Action-Hash($tae,$action,[string]$fingerprintPolicy='LEGACY_V1'){
    if($fingerprintPolicy-ceq'FULL_EVENT_GROUP_LAYOUT_V2'){
        $groupIndices=[Collections.Generic.Dictionary[object,int]]::new([Collections.Generic.ReferenceEqualityComparer]::Instance)
        $groups=@(for($index=0;$index-lt$action.EventGroups.Count;$index++){
            $group=$action.EventGroups[$index]
            if($null-eq$group-or$groupIndices.ContainsKey($group)){throw 'Complete TAE action has null or repeated group object identity'}
            $groupIndices.Add($group,$index)
            [ordered]@{Type=[int]$group.GroupType;Data=$group.GroupData}
        })
        $events=@(foreach($event in $action.Events){
            $groupIndex=-1
            if($null-ne$event.Group){
                if(-not$groupIndices.TryGetValue($event.Group,[ref]$groupIndex)){throw 'Complete TAE action event references a group outside its table'}
            }
            [ordered]@{Type=[int]$event.Type;Unk04=[int]$event.Unk04;
                StartBits=[BitConverter]::SingleToInt32Bits($event.StartTime);
                EndBits=[BitConverter]::SingleToInt32Bits($event.EndTime);
                StoredEndBits=[BitConverter]::SingleToInt32Bits($event.MemeEndTime);
                GroupIndex=$groupIndex;Parameters=[Convert]::ToHexString([byte[]]$event.GetParameterBytes($tae.BigEndian))}
        })
        $state=[ordered]@{Schema='EldenNR.TaeAction.FullEventGroupLayout.v2';
            ID=[long]$action.ID;AnimFileName=$action.AnimFileName;MiniHeader=$action.MiniHeader;
            EventGroups=$groups;Events=$events}
        return HashBytes ($utf8.GetBytes((ConvertTo-Json -InputObject $state -Depth 100 -Compress)))
    }
    if($fingerprintPolicy-cne'LEGACY_V1'){throw ('Unsupported TAE action fingerprint policy: '+$fingerprintPolicy)}
    $events=@(foreach($event in $action.Events){
        $bytes=[byte[]]$event.GetParameterBytes($tae.BigEndian);$n=$bytes.Length;while($n-gt 0-and$bytes[$n-1]-eq 0){$n--}
        $hex=if($n){[Convert]::ToHexString($bytes,0,$n)}else{''}
        $group=if($event.Group){$event.Group|ConvertTo-Json -Depth 8 -Compress}else{'null'}
        "$($event.Type)|$([BitConverter]::SingleToInt32Bits($event.StartTime))|$([BitConverter]::SingleToInt32Bits($event.EndTime))|$group|$hex"
    })
    return HashBytes ($utf8.GetBytes("$($action.ID)|$($action.AnimFileName)|$($action.MiniHeader|ConvertTo-Json -Depth 8 -Compress)|"+($events-join"`n")))
}

function Private-TaeHeader($t){
    [ordered]@{Format=[string]$t.Format;IsOldDemonsSoulsFormat_0x1000A=$t.IsOldDemonsSoulsFormat_0x1000A;IsOldDemonsSoulsFormat_0x10000=$t.IsOldDemonsSoulsFormat_0x10000;AnimCount2Value=$t.AnimCount2Value;BigEndian=$t.BigEndian;ID=$t.ID;Flags=[Convert]::ToHexString($t.Flags);SkeletonName=$t.SkeletonName;SibName=$t.SibName;EventBank=$t.EventBank}
}

function Private-TaeHeaderEqual($left,$right){
    foreach($key in $left.Keys){if((Json $left[$key])-cne(Json (Value $right $key))){return $false}}
    return $true
}
function Initialize-TaeMember {

            Need ((Value $create 'policy')-ceq'DECLARED_PRIVATE_NEW_TAE'-and[bool](Value $create 'expectedAbsent' $false)) 'TAE member creation requires a declared private initially absent member'
            Need ($exactId-and([string]$spec.memberName).EndsWith('.tae',[StringComparison]::OrdinalIgnoreCase)) 'Private TAE creation requires an explicit exact member identity'
            $donorPath=Resolve-Reference $task $spec.payload
            Need ((HashFile $donorPath)-ceq$create.acceptedMemberSha256) 'Private TAE accepted member identity differs'
            $creationDonor=[SoulsFormats.TAE]::Read($donorPath)
            $header=Private-TaeHeader $creationDonor
            Need (Private-TaeHeaderEqual $header $create.header) 'Private TAE donor header differs from declared metadata'
            $donorIds=@($creationDonor.Animations|ForEach-Object {[long]$_.ID}|Sort-Object)
            $declaredIds=@($create.actionIds|ForEach-Object {[long]$_}|Sort-Object)
            Need (($donorIds -join ',')-ceq($declaredIds -join ',')-and@($declaredIds|Select-Object -Unique).Count-eq$declaredIds.Count) 'Private TAE declaration must enumerate every donor action exactly once'
            if($null-eq$member){
                Need (-not$byName.ContainsKey([string]$spec.memberName)) 'Private TAE name is occupied at another member ID'
                Need (@($spec.actions|Where-Object {$null-ne$_.before}).Count-eq 0) 'Private TAE initial actions must declare absent preimages'
                $creationDonor.Animations.Clear()
                $member=[SoulsFormats.BinderFile]::new([SoulsFormats.Binder+FileFlags]$create.memberFlags,$id,[string]$spec.memberName,$creationDonor.Write())
                $binder.Files.Add($member);$byId[$id]=[Collections.Generic.List[object]]::new();$byId[$id].Add($member)
                $byName[[string]$spec.memberName]=[Collections.Generic.List[object]]::new();$byName[[string]$spec.memberName].Add($member);[void]$usedIds.Add($id)
                [void]$changed.Add($id);$script:applied++
                $script:resolutions.Add(@{componentId=$task.componentId;unit=$unit;resolution='DECLARED_PRIVATE_TAE_HEADER_CREATED';acceptedMemberSha256=$create.acceptedMemberSha256;actionIds=$declaredIds})
            }elseif($member.Name-ceq$spec.memberName){
                $existingTae=[SoulsFormats.TAE]::Read($member.Bytes)
                if(-not(Private-TaeHeaderEqual (Private-TaeHeader $existingTae) $create.header)){Conflict $task $unit $create.header (Private-TaeHeader $existingTae) $create.header 'PRIVATE_TAE_HEADER_CONFLICT';continue}
            }
}
function Apply-TaeActions {
    $fingerprintPolicy=[string](Value $spec 'actionFingerprintPolicy' 'LEGACY_V1')
    Need ($fingerprintPolicy-cin@('LEGACY_V1','FULL_EVENT_GROUP_LAYOUT_V2')) 'Unknown action fingerprint policy'
    if($fingerprintPolicy-cne'LEGACY_V1'){
        Need (@($spec.actions|Where-Object {Value $_ 'eventTypes'}).Count-eq0) 'Full group-table fingerprints cannot be combined with event-type-only operations'
    }

            $payloadBinder=Value $spec 'payloadBinder'
            if($payloadBinder){
                Need (-not(Value $spec 'payload')) 'TAE payload and payloadBinder are mutually exclusive'
                $payloadPath=Resolve-Reference $task $payloadBinder
                if(-not$script:assetBinders.ContainsKey($payloadPath)){$script:assetBinders[$payloadPath]=[SoulsFormats.BND4]::Read($payloadPath)}
                $wantedName=Value $spec 'payloadMemberName';Need (-not[string]::IsNullOrWhiteSpace($wantedName)) 'Exact TAE payloadMemberName is required'
                $wantedId=Value $spec 'payloadMemberId'
                $donorMembers=@($script:assetBinders[$payloadPath].Files|Where-Object {$_.Name-ceq$wantedName-and($null-eq$wantedId-or$_.ID-eq$wantedId)})
                Need ($donorMembers.Count-eq1) 'Missing/ambiguous exact TAE payload member'
                if(Value $spec 'acceptedMemberSha256'){Need ((HashBytes $donorMembers[0].Bytes)-ceq$spec.acceptedMemberSha256) 'TAE payload member identity differs'}
                $donor=[SoulsFormats.TAE]::Read($donorMembers[0].Bytes)
            }else{
                $donorBytes=[IO.File]::ReadAllBytes((Resolve-Reference $task $spec.payload))
                if(Value $spec 'payloadTransforms'){
                    $donorBytes=Convert-RecordedMemberPayload $spec $donorBytes
                    Need ((HashBytes $donorBytes)-ceq$spec.acceptedMemberSha256) 'Transformed TAE member identity differs'
                }
                $donor=[SoulsFormats.TAE]::Read($donorBytes)
            }
            foreach($header in @(Value $spec 'headerChanges' @())){
                $current=$object.($header.field)
                if($current-eq $header.after){$script:reused++;continue}
                if($current-ne $header.before){Conflict $task "$unit/header/$($header.field)" $header.before $current $header.after;continue}
                $object.($header.field)=$header.after;[void]$changed.Add($id);$script:applied++
            }
            foreach($op in $spec.actions){
                $actions=@($object.Animations|Where-Object ID -eq $op.id);Need ($actions.Count-le 1) 'Duplicate TAE action'
                if(Value $op 'eventTypes'){
                    Need ($actions.Count-eq1) 'Missing target TAE action for event-type merge'
                    $wanted=@($donor.Animations|Where-Object ID -eq $op.id);Need ($wanted.Count-eq1) 'Missing donor TAE action for event-type merge'
                    if((Apply-TaeEventTypes $task "$unit/action/$($op.id)" $object $actions[0] $donor $wanted[0] $op.eventTypes)-gt0){[void]$changed.Add($id)}
                    continue
                }
                $hash=if($actions.Count){Action-Hash $object $actions[0] $fingerprintPolicy}else{$null}
                # Historical TAE removal records use an empty string as the desired
                # fingerprint. Normalize that representation to an absent action so
                # Source replay and accepted-result Check are idempotent.
                $desiredHash=if([string]::IsNullOrEmpty([string](Value $op 'after'))){$null}else{[string]$op.after}
                if($hash-ceq $desiredHash){$script:reused++;continue}
                $preimageMatch=$hash-ceq $op.before
                foreach($preimage in @(Value $op 'acceptedPreimages' @())){if($hash-ceq$preimage){$preimageMatch=$true}}
                if(-not$preimageMatch){Conflict $task "$unit/action/$($op.id)" $op.before $hash $desiredHash;continue}
                if($actions.Count){[void]$object.Animations.Remove($actions[0])}
                if($desiredHash){$wanted=@($donor.Animations|Where-Object ID -eq $op.id);Need ($wanted.Count-eq 1) 'Missing TAE donor action';Need ((Action-Hash $donor $wanted[0] $fingerprintPolicy)-ceq $desiredHash) 'TAE donor fingerprint mismatch';$object.Animations.Add($wanted[0])}
                [void]$changed.Add($id);$script:applied++
            }
}
function Write-TaeMember {
    $rows=@($object.Animations|Sort-Object ID -Stable);$object.Animations.Clear();foreach($row in $rows){$object.Animations.Add($row)}
    if(Value $spec 'preserveExactParameterBytes' $false){
        if(-not('EldenNR.ExactTaeParameterLayout'-as[type])){Add-Type -Path (Join-Path $PSScriptRoot '../TaeExactEventEditTool/bin/TaeExactEventEditTool.dll')}
        $entry.member.Bytes=[EldenNR.ExactTaeParameterLayout]::Write($object)
    }else{$entry.member.Bytes=$object.Write()}
}
