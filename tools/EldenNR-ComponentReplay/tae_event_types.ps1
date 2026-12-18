# Exact same-count event-type replacement, preserving target ordering and groups.
function Tae-EventTypeHash($tae,$action,[int]$type) {
    $records=@(foreach($event in $action.Events){if($event.Type-ne$type){continue}
        $bytes=[byte[]]$event.GetParameterBytes($tae.BigEndian);$n=$bytes.Length
        while($n-gt0-and$bytes[$n-1]-eq0){$n--}
        $hex=if($n){[Convert]::ToHexString($bytes,0,$n)}else{''}
        $group=if($event.Group){$event.Group|ConvertTo-Json -Depth 8 -Compress}else{'null'}
        "$($event.Type)|$($event.Unk04)|$([BitConverter]::SingleToInt32Bits($event.StartTime))|$([BitConverter]::SingleToInt32Bits($event.EndTime))|$group|$hex"
    })
    $data=[Text.UTF8Encoding]::new($false).GetBytes($records-join"`n")
    return [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($data)).ToLowerInvariant()
}
function Apply-TaeEventTypes($task,$unit,$tae,$action,$donor,$donorAction,$changes) {
    $count=0
    foreach($change in $changes){
        $type=[int]$change.type;$hash=Tae-EventTypeHash $tae $action $type
        if($hash-ceq$change.after){$script:reused++;continue}
        if($hash-cne$change.before){Conflict $task "$unit/event-type/$type" $change.before $hash $change.after;continue}
        Need ((Tae-EventTypeHash $donor $donorAction $type)-ceq$change.after) 'TAE donor event-type identity differs'
        $indices=@(for($i=0;$i-lt$action.Events.Count;$i++){if($action.Events[$i].Type-eq$type){$i}})
        $wanted=@($donorAction.Events|Where-Object Type -eq $type)
        Need ($indices.Count-eq$wanted.Count-and$indices.Count-gt0) 'Event-type replacement requires equal nonzero counts'
        for($i=0;$i-lt$indices.Count;$i++){
            $old=$action.Events[$indices[$i]]
            Need ((Json $old.Group)-ceq(Json $wanted[$i].Group)) 'Event-type replacement cannot change group topology'
        }
        for($i=0;$i-lt$indices.Count;$i++){
            $old=$action.Events[$indices[$i]];$replacement=$wanted[$i].GetClone($tae.BigEndian)
            $replacement.Group=$old.Group;$action.Events[$indices[$i]]=$replacement
        }
        Need ((Tae-EventTypeHash $tae $action $type)-ceq$change.after) 'TAE event-type application readback differs'
        $script:applied++;$count++
    }
    return $count
}
