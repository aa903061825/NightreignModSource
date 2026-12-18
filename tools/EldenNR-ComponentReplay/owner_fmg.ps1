function Expand-FmgRows {

        $donor=[SoulsFormats.BND4]::Read((Resolve-Reference $task $task.spec.payload))
        foreach($name in $task.spec.memberNames){
            $sourceMembers=@($donor.Files|Where-Object {[IO.Path]::GetFileName($_.Name.Replace('\','/')) -ceq $name})
            $targetMembers=@($binder.Files|Where-Object {[IO.Path]::GetFileName($_.Name.Replace('\','/')) -ceq $name})
            Need ($sourceMembers.Count -eq 1-and$targetMembers.Count -eq 1) "Missing/ambiguous selected FMG member $name"
            $fmg=[SoulsFormats.FMG]::Read($sourceMembers[0].Bytes);$rows=[Collections.Generic.List[object]]::new()
            foreach($id in $task.spec.rowIds){
                $found=@($fmg.Entries|Where-Object ID -eq $id);Need ($found.Count -eq 1) "Missing/ambiguous FMG donor row $name/$id"
                $rows.Add(@{id=$id;occurrence=0;beforeExists=$false;before=$null;afterExists=$true;after=$found[0].Text;allowNullPlaceholder=[bool](Value $task.spec 'allowNullPlaceholder' $false)})
            }
            $normalizedTasks.Add([pscustomobject]@{kind='FMG_ROWS';componentId=$task.componentId;componentRoot=$task.componentRoot;spec=[pscustomobject]@{memberId=$targetMembers[0].ID;memberName=$targetMembers[0].Name;rows=@($rows)}})
        }
}
function Apply-FmgRows {

            # Rows by ID in entry order, kept in step with adds/removes below (a Where-Object scan per row took minutes on 30k-row tasks).
            $fmgIndex=[Collections.Generic.Dictionary[int,Collections.Generic.List[object]]]::new()
            foreach($fmgEntry in $object.Entries){$fmgRows=$null;if(-not$fmgIndex.TryGetValue($fmgEntry.ID,[ref]$fmgRows)){$fmgRows=[Collections.Generic.List[object]]::new();$fmgIndex[$fmgEntry.ID]=$fmgRows};$fmgRows.Add($fmgEntry)}
            foreach($op in $spec.rows){
                $fmgRows=$null;[void]$fmgIndex.TryGetValue([int]$op.id,[ref]$fmgRows)
                $rows=@(if($null-ne$fmgRows){$fmgRows});$old=if($op.occurrence-lt $rows.Count){$rows[$op.occurrence]}else{$null}
                $allowedOccurrences=Value $op 'allowedOccurrences'
                # An add already applied (accepted readback): the row holds its after text and the count is one past an allowed one.
                if($null-ne$allowedOccurrences-and$rows.Count-notin@($allowedOccurrences)-and$null-ne$old-and[bool]$op.afterExists-and-not[bool]$op.beforeExists-and$old.Text-ceq$op.after-and($rows.Count-1)-in@($allowedOccurrences)){$script:reused++;continue}
                if($null-ne$allowedOccurrences-and$rows.Count-notin@($allowedOccurrences)){Conflict $task "$unit/FMG/$($op.id)/occurrences" $allowedOccurrences $rows.Count 'declared exact row count' 'FMG_OCCURRENCE_CONFLICT';continue}
                $exists=$null-ne $old;$text=if($exists){$old.Text}else{$null}
                if($exists-eq[bool]$op.afterExists-and($text-ceq $op.after)){$script:reused++;continue}
                $nullPlaceholder = [bool](Value $op 'allowNullPlaceholder' $false) -and $exists -and $null -eq $text -and -not [bool]$op.beforeExists -and $null -eq $op.before -and [bool]$op.afterExists
                $preimageMatch=$exists-eq[bool]$op.beforeExists-and$text-ceq$op.before
                foreach($preimage in @(Value $op 'acceptedPreimages' @())){if($exists-eq[bool]$preimage.exists-and$text-ceq$preimage.value){$preimageMatch=$true}}
                if((-not$nullPlaceholder)-and(-not$preimageMatch)){Conflict $task "$unit/FMG/$($op.id)/$($op.occurrence)" $op.before $text $op.after 'TARGET_VALUE_CONFLICT' @{beforeExists=[bool]$op.beforeExists;currentExists=$exists;afterExists=[bool]$op.afterExists};continue}
                if([bool](Value $task.spec 'assertionOnly' $false)){$script:reused++;continue}
                if($nullPlaceholder){$script:resolutions.Add(@{componentId=$task.componentId;unit="$unit/FMG/$($op.id)/$($op.occurrence)";resolution='DECLARED_EMPTY_FMG_PLACEHOLDER_FILLED';before=$null;after=$op.after})}
                if($op.afterExists){if($exists){$old.Text=$op.after}else{Need ($rows.Count-eq $op.occurrence) 'FMG occurrence gap';$fmgNew=[SoulsFormats.FMG+Entry]::new([int]$op.id,[string]$op.after);$object.Entries.Add($fmgNew)
                    if($null-eq$fmgRows){$fmgRows=[Collections.Generic.List[object]]::new();$fmgIndex[[int]$op.id]=$fmgRows};$fmgRows.Add($fmgNew)}}else{[void]$object.Entries.Remove($old);[void]$fmgRows.Remove($old)}
                [void]$changed.Add($id);$script:applied++
            }
}
function Write-FmgMember {
    $rows=@($object.Entries|Sort-Object ID -Stable);$object.Entries.Clear();foreach($row in $rows){$object.Entries.Add($row)};$entry.member.Bytes=$object.Write()
}
