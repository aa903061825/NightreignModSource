function Same-ResourceListLines($spec,[byte[]]$current,[byte[]]$accepted){
    if(-not[bool](Value $spec 'resourceListLineEquivalence' $false)-or-not([string]$spec.memberName).EndsWith('.ffxreslist',[StringComparison]::OrdinalIgnoreCase)){return $false}
    try{
        $strict=[Text.UTF8Encoding]::new($false,$true)
        $left=$strict.GetString($current);$right=$strict.GetString($accepted)
        if($left.Contains([char]0)-or$right.Contains([char]0)){return $false}
        return $left.Replace("`r`n","`n")-ceq$right.Replace("`r`n","`n")
    }catch{return $false}
}
function Apply-BinderMember {

            if($null-eq$payloadRecord){$payloadRecord=Binder-Payload $task}
            $payloadPath=$payloadRecord.path;$bytes=$payloadRecord.bytes
            $desiredMemberName=if($fxrIdentity-and$fxrIdentity.members.Count-and$null-ne$member){[string]$member.Name}else{[string]$spec.memberName}
            if($restore){
                $restoration=Test-InheritedResourceList $task $binder $bytes
                if(-not$restoration.ok){Conflict $task $unit $restore $restoration.details $spec.acceptedSha256 'INHERITED_RESOURCE_DEPENDENCY_GUARD_REJECTED';continue}
                $restorationProof=$restoration.proof
            }
            if($member){
                $current=HashBytes $member.Bytes
                # beforeFlags (as in BINDER_MEMBER_REMOVE) makes the storage flags part of the pre/post image: memberFlags is the
                # SoulsFormats FileFlags value written back (BND4 stores it bit-reversed: 2 = raw 0x40).
                $beforeFlags=Value $spec 'beforeFlags'
                if($null-ne$beforeFlags){
                    $afterFlags=[int](Value $spec 'memberFlags' -1)
                    if($afterFlags-lt0){Conflict $task $unit 'memberFlags with beforeFlags' $null $null 'BINDER_MEMBER_FLAGS_AFTER_MISSING';continue}
                    if([int]$member.Flags-ne$afterFlags-and[int]$member.Flags-ne[int]$beforeFlags){Conflict $task $unit ([int]$beforeFlags) ([int]$member.Flags) $afterFlags 'BINDER_MEMBER_FLAGS_CONFLICT';continue}
                    if($member.Name-ceq $desiredMemberName-and$current-ceq $spec.acceptedSha256-and[int]$member.Flags-ne$afterFlags){
                        $member.Flags=[SoulsFormats.Binder+FileFlags]$afterFlags;[void]$changed.Add($id);$script:applied++
                        $script:resolutions.Add(@{componentId=$task.componentId;unit=$unit;resolution='DECLARED_BINDER_MEMBER_FLAGS_CHANGED';actualId=$id;sha256=$current;beforeFlags=[int]$beforeFlags;afterFlags=$afterFlags});continue
                    }
                }
                if($member.Name-ceq $desiredMemberName-and$current-ceq $spec.acceptedSha256){$script:reused++;if($id-ne[int]$spec.memberId){$script:resolutions.Add(@{componentId=$task.componentId;unit=$unit;resolution='BYTE_IDENTICAL_NAMED_RESOURCE_REUSED';actualId=$id;sha256=$current})};continue}
                if($member.Name-ceq$spec.memberName-and(Same-ResourceListLines $spec $member.Bytes $bytes)){
                    $script:reused++;$script:resolutions.Add(@{componentId=$task.componentId;unit=$unit;resolution='DECLARED_RESOURCE_LIST_LINES_EQUAL';actualId=$id;preservedSha256=$current;acceptedSha256=$spec.acceptedSha256});continue
                }
                $beforeName=if($fxrIdentity-and$fxrIdentity.members.Count){$desiredMemberName}else{Value $spec 'beforeName' $spec.memberName}
                if($member.Name-cne $beforeName-or$current-cne(Value $spec 'beforeSha256')){
                    $sameNamed=@(if($byName.ContainsKey([string]$spec.memberName)){$byName[[string]$spec.memberName]})
                    $details=@{currentId=$member.ID;currentName=$member.Name;desiredName=$spec.memberName;finding=if($fxrIdentity){'SAME_FXR_RUNTIME_DIFFERENT_BYTES'}elseif($member.Name-cne$spec.memberName){'DIFFERENT_NAMED_RESOURCE_IN_REQUESTED_SLOT'}else{'SAME_NAME_DIFFERENT_BYTES'};namedCandidates=@($sameNamed|ForEach-Object {@{id=$_.ID;name=$_.Name;sha256=(HashBytes $_.Bytes)}})}
                    if($fxrIdentity){$details.runtimeId=$fxrIdentity.runtimeId;$details.leaf=$fxrIdentity.leaf}
                    $reason=if($fxrIdentity){'FXR_RUNTIME_CONTENT_CONFLICT'}else{'MEMBER_ID_OR_CONTENT_CONFLICT'}
                    Conflict $task $unit (Value $spec 'beforeSha256') $current $spec.acceptedSha256 $reason $details;continue
                }
                $oldName=[string]$member.Name
                if($oldName-cne$desiredMemberName){
                    if($byName.ContainsKey([string]$spec.memberName)-and$byName[[string]$spec.memberName].Count -gt 0){Conflict $task $unit $oldName 'new name already present' $spec.memberName;continue}
                    [void]$byName[$oldName].Remove($member)
                    if(-not$byName.ContainsKey([string]$spec.memberName)){$byName[[string]$spec.memberName]=[Collections.Generic.List[object]]::new()}
                    $byName[[string]$spec.memberName].Add($member)
                }
                $member.Bytes=$bytes;$member.Name=$desiredMemberName
                if($null-ne$beforeFlags){$member.Flags=[SoulsFormats.Binder+FileFlags]$afterFlags}
            }else{
                $names=@(if($byName.ContainsKey([string]$spec.memberName)){$byName[[string]$spec.memberName]})
                if($names.Count-or((Value $spec 'beforeSha256')-and$null-eq$restorationProof)){Conflict $task $unit 'absent member with unique name' 'name occupied or before member missing' $spec.acceptedSha256;continue}
                if($null-ne$restorationProof){$script:resolutions.Add(@{componentId=$task.componentId;unit=$unit;resolution='DECLARED_INHERITED_RESOURCE_LIST_RESTORED_AFTER_COMPLETE_DEPENDENCY_VERIFICATION';proof=$restorationProof})}
                $flags=Value $spec 'memberFlags'
                if($null-eq $flags){$template=Value $spec 'templateName';$templates=@($binder.Files|Where-Object {[IO.Path]::GetFileName($_.Name.Replace('\','/'))-ceq $template});Need ($templates.Count-eq 1) "Missing unique template for $unit";$flags=$templates[0].Flags}
                $member=[SoulsFormats.BinderFile]::new([SoulsFormats.Binder+FileFlags]$flags,$id,[string]$spec.memberName,$bytes);$binder.Files.Add($member)
                if(-not$byId.ContainsKey($id)){$byId[$id]=[Collections.Generic.List[object]]::new()};$byId[$id].Add($member)
                if(-not$byName.ContainsKey([string]$spec.memberName)){$byName[[string]$spec.memberName]=[Collections.Generic.List[object]]::new()};$byName[[string]$spec.memberName].Add($member);[void]$usedIds.Add($id)
            }
            if($fxrIdentity){
                Register-FxrRuntime $fxrIndex $member $fxrIdentity.runtimeId (Value $fxrIdentity 'preservedMemberName')
                $identityRepair=Value $fxrIdentity 'runtimeIdentityRepairProof'
                if($identityRepair){$script:resolutions.Add(@{componentId=$task.componentId;unit=$unit;resolution='EXACT_DECLARED_FXR_RUNTIME_IDENTITY_REPAIRED';proof=$identityRepair})}
            }
            [void]$changed.Add($id);$script:applied++;continue
}
