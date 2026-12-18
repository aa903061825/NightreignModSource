function Apply-BinderStorageRelocations($binder,$tasks,$byId,$byName,$usedIds,$changed) {
    # Relocate existing SFX members, or explicitly repair native ANIBND HKX IDs,
    # before ordinary content edits. Connected moves
    # (including swaps and cycles) commit together; an unrelated group may proceed.
    $blocked=[Collections.Generic.HashSet[object]]::new()
    $plans=[Collections.Generic.Dictionary[string,object]]::new([StringComparer]::Ordinal)
    foreach($task in $tasks){
        $move=Value $task.spec 'storageRelocation'
        if($null-eq$move){continue}
        $spec=$task.spec;$name=[string](Value $spec 'memberName');$before=Value $move 'beforeId';$after=Value $spec 'memberId'
        $beforeHash=Value $move 'beforeSha256'
        $physical=([string]$request.physicalPath).Replace('\','/')
        $sfx=$physical.StartsWith('sfx/',[StringComparison]::OrdinalIgnoreCase)
        $nativeHkx=$false
        $leaf=$name.Replace('\','/').Split('/')[-1]
        if($physical-match'^chr/c\d{4}(?:_[a-z0-9]+)*\.anibnd(?:\.dcx)?$'-and$leaf-match'^a(?<group>\d{3})_(?<action>\d{6})\.hkx$'){
            $animationKey=([long]$Matches.group*1000000L)+[long]$Matches.action
            $nativeHkx=(Value $move 'identityPolicy')-ceq'NATIVE_ANIBND_HKX_RESOURCE_ID_V1'
            $nativeHkx=$nativeHkx-and$animationKey-gt9999999-and$animationKey-lt1000000000
            $nativeHkx=$nativeHkx-and$before-eq$animationKey-and$after-eq(1000000000L+$animationKey)
            $nativeHkx=$nativeHkx-and([string]$beforeHash).ToLowerInvariant()-ceq([string](Value $spec 'acceptedSha256')).ToLowerInvariant()
        }
        $valid=$task.kind-ceq'BINDER_MEMBER'-and($sfx-or$nativeHkx)
        $valid=$valid-and[bool](Value $spec 'requireExactId' $true)-and-not[string]::IsNullOrWhiteSpace($name)
        $valid=$valid-and($before-is[int]-or$before-is[long])-and($after-is[int]-or$after-is[long])
        $valid=$valid-and$before-ge0-and$before-le[int]::MaxValue-and$after-ge0-and$after-le[int]::MaxValue-and$before-ne$after
        $valid=$valid-and([string]$beforeHash)-cmatch'^[a-fA-F0-9]{64}$'-and([string](Value $spec 'acceptedSha256'))-cmatch'^[a-fA-F0-9]{64}$'
        $valid=$valid-and((Value $spec 'beforeName' $name)-ceq$name)
        if(-not$valid){
            Conflict $task "storage/$name" 'explicit SFX storage or native ANIBND HKX ID repair, exact IDs and SHA-256 preimage' $move $after 'INVALID_BINDER_STORAGE_RELOCATION'
            [void]$blocked.Add($task);continue
        }
        if($plans.ContainsKey($name)){
            $plan=$plans[$name];$plan.tasks.Add($task)
            if($plan.before-ne$before-or$plan.after-ne$after-or$plan.beforeHash-cne$beforeHash-or$plan.afterHash-cne$spec.acceptedSha256){
                $plan.errors.Add('Conflicting relocation declarations for the same member')
            }
            continue
        }
        $plan=@{name=$name;before=[int]$before;after=[int]$after;beforeHash=([string]$beforeHash).ToLowerInvariant();afterHash=([string]$spec.acceptedSha256).ToLowerInvariant();tasks=[Collections.Generic.List[object]]::new();edges=[Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal);errors=[Collections.Generic.List[string]]::new();member=$null;already=$false}
        $plan.tasks.Add($task);$plans.Add($name,$plan)
    }
    foreach($plan in $plans.Values){
        $matches=@(if($byName.ContainsKey($plan.name)){$byName[$plan.name]})
        if($matches.Count-ne1){$plan.errors.Add('Missing or ambiguous exact member name');continue}
        $plan.member=$matches[0];$member=$plan.member;$hash=HashBytes $member.Bytes
        if($member.ID-ne$plan.before-and$member.ID-ne$plan.after){$plan.errors.Add("Unexpected existing ID $($member.ID)")}
        if($hash-cne$plan.beforeHash-and$hash-cne$plan.afterHash){$plan.errors.Add('Member content differs from both declared before and accepted bytes')}
        $range=Value $plan.tasks[0].spec 'storageSlotRange'
        if($range){
            $minimum=Value $range 'minimum';$maximum=Value $range 'maximum'
            if(($minimum-isnot[int]-and$minimum-isnot[long])-or($maximum-isnot[int]-and$maximum-isnot[long])-or$minimum-lt0-or$maximum-gt[int]::MaxValue-or$minimum-gt$maximum-or$plan.after-lt$minimum-or$plan.after-gt$maximum){$plan.errors.Add('Destination is outside the declared storage band')}
        }
        try{
            $payload=Binder-Payload $plan.tasks[0]
            if($plan.name.EndsWith('.fxr',[StringComparison]::OrdinalIgnoreCase)){
                $runtimeId=[int](Read-FxrIdentity $member.Bytes).Id
                $afterRuntimeId=[int](Read-FxrIdentity $payload.bytes).Id
                $leaf=Fxr-Leaf $plan.name
                if($runtimeId-ne$afterRuntimeId-or$leaf-cne('f'+$runtimeId.ToString('D9')+'.fxr')){$plan.errors.Add('Storage relocation cannot rename a runtime FXR or its logical file')}
                $runtimeDuplicates=@($binder.Files|Where-Object {(Fxr-Leaf $_.Name)-ceq$leaf})
                if($runtimeDuplicates.Count-ne1){$plan.errors.Add('Multiple runtime FXR members have the selected logical name')}
            }
        }catch{$plan.errors.Add($_.Exception.Message)}
        $plan.already=$member.ID-eq$plan.after
    }
    # Matching effect/resource-list moves form one rendering unit, even when
    # their numeric slot swaps are otherwise independent.
    foreach($plan in $plans.Values){
        $leaf=Fxr-Leaf $plan.name
        if($leaf-match'^(f\d+)\.(fxr|ffxreslist)$'){
            $stem=$Matches[1]
            foreach($other in $plans.Values){
                if($other.name-cne$plan.name-and(Fxr-Leaf $other.name)-in@("$stem.fxr","$stem.ffxreslist")){[void]$plan.edges.Add($other.name);[void]$other.edges.Add($plan.name)}
            }
            foreach($invalid in $blocked){
                if((Fxr-Leaf ([string](Value $invalid.spec 'memberName')))-in@("$stem.fxr","$stem.ffxreslist")){$plan.errors.Add('The paired effect/resource-list relocation declaration is invalid')}
            }
        }
        foreach($invalid in $blocked){
            if((Value $invalid.spec 'memberId')-eq$plan.after){$plan.errors.Add('An invalid relocation also claims this destination')}
        }
    }
    # Resolve all occupancy against the unmodified binder, never recipe order.
    foreach($plan in $plans.Values){
        foreach($other in $plans.Values){
            if($other.name-ceq$plan.name){continue}
            if($other.after-eq$plan.after){
                [void]$plan.edges.Add($other.name);[void]$other.edges.Add($plan.name)
                $plan.errors.Add('Two different members require the same destination ID')
            }
        }
        foreach($occupant in @(if($byId.ContainsKey($plan.after)){$byId[$plan.after]})){
            if([object]::ReferenceEquals($occupant,$plan.member)){continue}
            if($plans.ContainsKey([string]$occupant.Name)){
                $other=$plans[[string]$occupant.Name]
                [void]$plan.edges.Add($other.name);[void]$other.edges.Add($plan.name)
                if($other.after-eq$plan.after){$plan.errors.Add('Destination occupant does not move away')}
            }else{$plan.errors.Add("Destination occupied by an unselected member: $($occupant.Name)")}
        }
        foreach($task in $tasks){
            if((Value $task.spec 'storageRelocation')-or-not[bool](Value $task.spec 'requireExactId' $true)){continue}
            if((Value $task.spec 'memberId')-eq$plan.after-and(Value $task.spec 'memberName')-cne$plan.name){$plan.errors.Add('Destination also claimed by a different exact non-relocation operation')}
        }
    }
    $seen=[Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach($start in $plans.Keys){
        if($seen.Contains($start)){continue}
        $queue=[Collections.Generic.Queue[string]]::new();$queue.Enqueue($start)
        $group=[Collections.Generic.List[object]]::new()
        while($queue.Count){$name=$queue.Dequeue();if(-not$seen.Add($name)){continue};$plan=$plans[$name];$group.Add($plan);foreach($next in $plan.edges){$queue.Enqueue($next)}}
        $errors=@($group|ForEach-Object {$_.errors}|Select-Object -Unique)
        if($errors.Count){
            foreach($plan in $group){foreach($task in $plan.tasks){
                [void]$blocked.Add($task)
                Conflict $task "storage/$($plan.name)" @{id=$plan.before;sha256=$plan.beforeHash} $(if($plan.member){@{id=$plan.member.ID;sha256=(HashBytes $plan.member.Bytes)}}else{$null}) $plan.after 'BINDER_STORAGE_RELOCATION_TRANSACTION_REJECTED' @{members=@($group|ForEach-Object name);reasons=$errors}
            }}
            continue
        }
        foreach($plan in $group){
            if($plan.already){$script:resolutions.Add(@{componentId=$plan.tasks[0].componentId;resolution='EXISTING_MEMBER_STORAGE_ALREADY_PRESENT';name=$plan.name;id=$plan.after});continue}
            $old=[int]$plan.member.ID;$plan.member.ID=$plan.after;[void]$changed.Add($plan.after);$script:applied++
            $script:slotRemaps.Add(@{componentId=$plan.tasks[0].componentId;name=$plan.name;beforeId=$old;actualId=$plan.after;scope='EXPLICIT_EXISTING_MEMBER_STORAGE_RELOCATION';transactionMembers=@($group|ForEach-Object name)})
        }
    }
    $byId.Clear();$usedIds.Clear()
    foreach($member in $binder.Files){
        $id=[int]$member.ID;if(-not$byId.ContainsKey($id)){$byId[$id]=[Collections.Generic.List[object]]::new()}
        $byId[$id].Add($member);[void]$usedIds.Add($id)
    }
    return @{blockedTasks=$blocked}
}
