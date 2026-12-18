function Read-FxrIdentity([byte[]]$bytes) {
    # Same read-only marker-1 normalization as the existing CastVisual-Port
    # FxrCommands.LoadFxr. Never return or write the normalized byte buffer.
    $parseBytes=$bytes
    if($bytes.Length-ge16-and$bytes[0]-eq70-and$bytes[1]-eq88-and$bytes[2]-eq82-and$bytes[3]-eq0-and[BitConverter]::ToInt16($bytes,4)-eq1-and[BitConverter]::ToUInt16($bytes,6)-in@(4,5)-and[BitConverter]::ToInt32($bytes,8)-eq1){
        $parseBytes=[byte[]]$bytes.Clone();$parseBytes[4]=0;$parseBytes[5]=0
        Need ([SoulsFormats.FXR3]::Is($parseBytes)) 'Nightreign marker-1 FXR failed the existing structural header guard'
    }
    return [SoulsFormats.FXR3]::Read($parseBytes)
}
function Binder-Payload($task) {
    $spec=$task.spec;$payloadBinder=Value $spec 'payloadBinder';$sourceName=$null
    if($payloadBinder){
        Need (-not(Value $spec 'payload')) 'Binder payload and payloadBinder are mutually exclusive'
        $path=Resolve-Reference $task $payloadBinder
        if(Value $spec 'payloadBinderSha256'){Need ((HashFile $path)-ceq$spec.payloadBinderSha256) 'Declared binder-sourced material container identity differs'}
        if(-not$script:assetBinders.ContainsKey($path)){$script:assetBinders[$path]=[SoulsFormats.BND4]::Read($path)}
        $wantedName=Value $spec 'payloadMemberName';Need (-not[string]::IsNullOrWhiteSpace($wantedName)) 'Exact payloadMemberName is required for binder-sourced material'
        $wantedId=Value $spec 'payloadMemberId'
        $members=@($script:assetBinders[$path].Files|Where-Object {$_.Name-ceq$wantedName-and($null-eq$wantedId-or$_.ID-eq$wantedId)})
        Need ($members.Count-eq1) 'Missing/ambiguous exact binder payload member'
        $bytes=$members[0].Bytes;$sourceName=$members[0].Name
    }else{$path=Resolve-Reference $task $spec.payload;$bytes=[IO.File]::ReadAllBytes($path)}
    if(@(Value $spec 'payloadTransforms' @()).Count){$bytes=Convert-RecordedMemberPayload $spec $bytes}
    Need ((HashBytes $bytes)-ceq$spec.acceptedSha256) "Payload identity mismatch: $path"
    return @{path=$path;bytes=$bytes;sourceName=$sourceName}
}
function Fxr-Leaf([string]$name) {[IO.Path]::GetFileName($name.Replace('\','/')).ToLowerInvariant()}
function Read-FxrRuntimeId([byte[]]$bytes) {
    $fxr=Read-FxrIdentity $bytes
    Need ($bytes.Length-ge16) 'FXR runtime header is truncated'
    # FXR3 exposes a signed CLR Int32. The on-disk runtime word is uint32;
    # preserve its bits rather than narrowing a legitimate resource identity.
    $parsed=[BitConverter]::ToUInt32([BitConverter]::GetBytes([int32]$fxr.Id),0)
    $raw=[BitConverter]::ToUInt32($bytes,12)
    Need ($parsed-eq$raw) 'FXR typed runtime ID differs from its physical uint32 header'
    return [uint32]$raw
}
function New-FxrIndex($binder) {
    $records=[Collections.Generic.List[object]]::new()
    foreach($member in $binder.Files){
        if(-not([string]$member.Name).EndsWith('.fxr',[StringComparison]::OrdinalIgnoreCase)){continue}
        $record=@{member=$member;leaf=(Fxr-Leaf $member.Name);runtimeId=$null;parseError=$null}
        try{$record.runtimeId=Read-FxrRuntimeId $member.Bytes}catch{$record.parseError=$_.Exception.Message}
        $records.Add($record)
    }
    return @{records=$records}
}
function Resolve-FxrRuntime($index,$task,$payload) {
    try{
        $runtimeId=Read-FxrRuntimeId $payload.bytes
        $leaf='f'+$runtimeId.ToString('D9')+'.fxr'
        $spec=$task.spec
        $existingRuntime=Value $spec 'preservedExistingRuntimeId'
        if($null-ne$existingRuntime){
            # An in-place edit of one existing legacy slot preserves its filename and
            # parsed header. Its aliases stay indexed for every other request.
            Need (($existingRuntime-is[int]-or$existingRuntime-is[long])-and$existingRuntime-eq$runtimeId) 'Preserved FXR header ID differs from the payload'
            Need ((Value $spec 'requireExactId')-is[bool]-and$spec.requireExactId) 'Preserved FXR requires an explicit exact slot'
            Need ((Value $spec 'beforeName' $spec.memberName)-ceq$spec.memberName) 'Preserved FXR cannot be renamed'
            Need (-not(Value $spec 'storageRelocation')-and-not(Value $spec 'runtimeIdentityRepair')-and-not(Value $spec 'preservedRuntimeAliases')) 'Preserved FXR cannot be combined with an identity or storage change'
            Need ((Fxr-Leaf $spec.memberName)-cmatch'^f[0-9]{9,10}\.fxr$'-and(Fxr-Leaf $spec.memberName)-cne$leaf) 'Preserved FXR must have a legacy filename/header mismatch'
            if($payload.sourceName){Need ($payload.sourceName-ceq$spec.memberName) 'Preserved FXR binder payload must retain the exact filename'}
            Need ($spec.beforeSha256-cmatch'^[0-9a-f]{64}$') 'Preserved FXR needs an exact preimage hash'
            $sameSlot=@($index.records|Where-Object {$_.member.ID-eq$spec.memberId})
            $sameLeaf=@($index.records|Where-Object {$_.leaf-ceq(Fxr-Leaf $spec.memberName)})
            Need ($sameSlot.Count-eq1-and$sameLeaf.Count-eq1-and$sameSlot[0].member.Name-ceq$spec.memberName) 'Preserved FXR slot or filename is missing or ambiguous'
            $record=$sameSlot[0]
            Need ($null-eq$record.parseError-and$record.runtimeId-eq$runtimeId) 'Preserved FXR preimage has a different parsed header ID'
            Need ([int]$record.member.Flags-eq(Value $spec 'memberFlags')-and(Value $spec 'beforeFlags' $spec.memberFlags)-eq$spec.memberFlags) 'Preserved FXR must retain its Binder flags'
            $current=HashBytes $record.member.Bytes
            Need ($current-ceq$spec.beforeSha256-or$current-ceq$spec.acceptedSha256) 'Preserved FXR preimage hash differs'
            return @{ok=$true;runtimeId=$runtimeId;leaf=$record.leaf;members=@($record.member);preservedMemberName=$spec.memberName}
        }
        Need ((Fxr-Leaf $task.spec.memberName)-ceq$leaf) 'Source declared FXR filename does not match parsed runtime ID'
        if($payload.sourceName){Need ((Fxr-Leaf $payload.sourceName)-ceq$leaf) 'Source binder FXR filename does not match parsed runtime ID'}
        $beforeName=Value $task.spec 'beforeName'
        if($beforeName){Need ((Fxr-Leaf $beforeName)-ceq$leaf) 'FXR runtime-ID renames need a separate explicit consumer-remap adapter'}
        $repair=Value $task.spec 'runtimeIdentityRepair';$repairProof=$null
        if($repair){
            $keys=@(if($repair-is[Collections.IDictionary]){$repair.Keys}else{$repair.PSObject.Properties.Name})
            Need ($keys.Count-eq5-and@($keys|Where-Object {$_-notin@('beforeRuntimeId','afterRuntimeId','memberId','memberName','beforeSha256')}).Count-eq0) 'FXR identity repair requires the complete exact preimage declaration'
            foreach($field in 'beforeRuntimeId','afterRuntimeId'){
                $number=Value $repair $field
                Need (($number-is[int]-or$number-is[long]-or$number-is[uint32])-and$number-ge0-and$number-le[uint32]::MaxValue) 'FXR identity repair runtime IDs must be uint32 integers'
            }
            $slot=Value $repair 'memberId'
            Need (($slot-is[int]-or$slot-is[long])-and$slot-ge[int32]::MinValue-and$slot-le[int32]::MaxValue) 'FXR identity repair requires an exact signed Binder member slot'
            Need ([uint32]$repair.afterRuntimeId-eq$runtimeId-and[uint32]$repair.beforeRuntimeId-ne$runtimeId) 'FXR identity repair source/destination IDs differ from the actual payload'
            Need ($repair.memberName-ceq$task.spec.memberName-and$repair.beforeSha256-cmatch'^[0-9a-f]{64}$'-and$repair.beforeSha256-ceq(Value $task.spec 'beforeSha256')) 'FXR identity repair exact member name or preimage hash differs'
        }
        $preserved=@{}
        foreach($guard in @(Value $task.spec 'preservedRuntimeAliases' @())) {
            # Existing differently named resources are not candidates for this
            # replacement. Exclude only explicitly pinned, untouched aliases.
            Need (-not$preserved.ContainsKey([string]$guard.memberName)) 'Duplicate preserved FXR alias declaration'
            $alias=@($index.records|Where-Object {$_.member.Name-ceq$guard.memberName-and$_.member.ID-eq$guard.memberId})
            Need ($alias.Count-eq1) 'Preserved FXR alias is missing or ambiguous'
            $a=$alias[0]
            Need ($null-eq$a.parseError-and$a.runtimeId-eq$runtimeId-and$a.runtimeId-eq$guard.runtimeId-and$a.leaf-cne$leaf) 'Preserved FXR alias runtime/filename relation differs'
            Need ((HashBytes $a.member.Bytes)-ceq$guard.sha256) 'Preserved FXR alias bytes changed'
            $preserved[[string]$guard.memberName]=$true
        }
        $matches=@($index.records|Where-Object {($_.runtimeId-eq$runtimeId-or$_.leaf-ceq$leaf)-and-not$preserved.ContainsKey([string]$_.member.Name)})
        foreach($match in $matches){
            if($null-eq$match.parseError-and$match.runtimeId-eq$runtimeId-and$match.leaf-ceq$leaf){continue}
            # Replace one fully parsed, explicitly owned legacy header/name
            # mismatch with a canonical incoming definition. No malformed
            # source, missing hash, different slot/name, or alias is admitted.
            Need ($repair-and$null-eq$match.parseError-and$match.leaf-ceq$leaf-and$match.member.Name-ceq$repair.memberName-and$match.member.ID-eq$repair.memberId-and$match.runtimeId-eq[uint32]$repair.beforeRuntimeId-and(HashBytes $match.member.Bytes)-ceq$repair.beforeSha256) 'Target FXR filename/runtime identity is malformed or cannot be parsed in the touched scope'
            Need ($null-eq$repairProof) 'FXR identity repair is ambiguous'
            $repairProof=@{memberId=$match.member.ID;memberName=$match.member.Name;beforeRuntimeId=[uint32]$match.runtimeId;afterRuntimeId=$runtimeId;beforeSha256=$repair.beforeSha256;afterSha256=(HashBytes $payload.bytes);typedPreimageParsed=$true;canonicalIncomingFilenameAndUint32Header=$true}
        }
        return @{ok=$true;runtimeId=$runtimeId;leaf=$leaf;members=@($matches|ForEach-Object {$_.member});runtimeIdentityRepairProof=$repairProof}
    }catch{return @{ok=$false;details=$_.Exception.Message}}
}
function Register-FxrRuntime($index,$member,[uint32]$runtimeId,[string]$preservedMemberName) {
    $matchesName=if($preservedMemberName){$member.Name-ceq$preservedMemberName}else{(Fxr-Leaf $member.Name)-ceq('f'+$runtimeId.ToString('D9')+'.fxr')}
    Need ($matchesName-and(Read-FxrRuntimeId $member.Bytes)-eq$runtimeId) 'Written FXR filename/runtime identity differs'
    $records=@($index.records|Where-Object {[object]::ReferenceEquals($_.member,$member)})
    Need ($records.Count-le1) 'Repeated FXR index member identity'
    if($records.Count){$records[0].runtimeId=$runtimeId;$records[0].leaf=Fxr-Leaf $member.Name;$records[0].parseError=$null}
    else{$index.records.Add(@{member=$member;leaf=(Fxr-Leaf $member.Name);runtimeId=$runtimeId;parseError=$null})}
}
. (Join-Path $PSScriptRoot 'binder_payload_transforms.ps1')
