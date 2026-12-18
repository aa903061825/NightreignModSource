function Test-ParamAcceptedAddedOccurrence([bool]$InspectOnly,[string]$Kind,[int]$Occurrence,[int[]]$Allowed,[int]$Count,[bool]$HasSelector,[bool]$AssertionOnly) {
    # A read-only final-state check may see the one row created from absence.
    # This only advances to the mandatory complete donor/field comparison below.
    # Compose, selectors, duplicate occurrences and assertion-only rows retain
    # their exact declared preimage cardinality checks.
    return ($InspectOnly -and $Kind.ToUpperInvariant() -in @('ADDED','ADD') -and
        $Occurrence -eq 0 -and $Allowed.Count -eq 1 -and $Allowed[0] -eq 0 -and
        $Count -eq 1 -and -not $HasSelector -and -not $AssertionOnly)
}

function Set-ParamOutputEncoding {

    $levels=@(@(foreach($task in $request.tasks){$level=Value $task.spec 'outputZstdLevel';if($null-ne$level){[int]$level}})|Select-Object -Unique)

    if(-not$levels.Count){return}

    Need ($levels.Count-eq1-and$levels[0]-ge1-and$levels[0]-le22) 'PARAM output Zstd levels conflict or are out of range'

    $cli=Join-Path $request.projectRoot 'tools/Nightreign-Regulation-CLI/dist/win-x64/nr-regulation.exe'

    $encoded=Join-Path $request.workRoot 'param-explicit-zstd.bin'

    $proofPath=Join-Path $request.workRoot 'param-explicit-zstd-report.json'

    $log=& $cli roundtrip --input $request.outputFile --output $encoded --zstd-level $levels[0] --report $proofPath --force 2>&1

    Need ($LASTEXITCODE-eq0-and[IO.File]::Exists($encoded)-and[IO.File]::Exists($proofPath)) "Explicit PARAM Zstd encoding failed: $log"

    $proof=Get-Content -LiteralPath $proofPath -Raw -Encoding UTF8|ConvertFrom-Json -Depth 100

    Need ($proof.passed-and$proof.audit.uncompressedBinderByteIdentical-and$proof.audit.containerMetadataIdentical-and$proof.audit.memberDifferences.Count-eq0) 'Explicit PARAM encoding changed uncompressed content'

    [IO.File]::Move($encoded,$request.outputFile,$true)

}



function Typed($value,[type]$type){

    if($type-eq[byte[]]){

        if($value-is[string]-and$value.StartsWith('hex:')){return ,([Convert]::FromHexString($value.Substring(4)))}

        if($value-is[array]){return ,([byte[]]$value)}

        $hex=Value $value 'hex'

        if($null-ne $hex){return ,([Convert]::FromHexString([string]$hex))}

        throw 'Byte field requires actual bytes, not a descriptive hash'

    }

    return [Convert]::ChangeType($value,$type,[Globalization.CultureInfo]::InvariantCulture)

}



function SameField($column,$row,$value){

    $actual=$column.GetValue($row)

    if($actual-is[byte[]]){

        $hash=Value $value 'sha256'

        if($hash){return (HashBytes $actual)-ceq $hash}

    }

    return Equal $actual (Typed $value $column.ValueType)

}



function New-CompatibleEmptyParam($basis,$def,[uint64]$version){

    $typed=[Andre.Formats.Param]::new($def,$basis.BigEndian,$version)

    foreach($name in @('Format2D','Format2E','ParamdefDataVersion','ParamdefFormatVersion','Unk06','ParamType')){

        $typed.$name=$basis.$name

    }

    return $typed

}



function Complete-RemovalFields($rowSpec,$record,$selector){

    if($null-ne$rowSpec.PSObject.Properties['fields']){return @(Value $rowSpec 'fields' @())}

    Need ($null-ne$selector) 'Complete removeMatching selector is required when explicit fields are absent'

    $names=@($selector.PSObject.Properties.Name)

    Need ($names.Count-eq$record.columns.Count-and@($names|Where-Object {-not$record.columns.ContainsKey($_)}).Count-eq0) 'Complete removeMatching selector must match every PARAMDEF column exactly'

    return @($selector.PSObject.Properties|ForEach-Object {[ordered]@{field=$_.Name;before=$_.Value}})

}



function Get-Regulation([string]$path){

    if(-not$script:donors.ContainsKey($path)){$script:donors[$path]=[SoulsFormats.SFUtil]::DecryptNightreignRegulation($path)}

    return $script:donors[$path]

}



function Get-Param($binder,[string]$table,[string]$identity){

    $key="$identity|$table"

    if($script:params.ContainsKey($key)){return $script:params[$key]}

    $members=@($binder.Files|Where-Object {[IO.Path]::GetFileNameWithoutExtension($_.Name.Replace('\','/'))-ceq $table})

    Need ($members.Count-eq 1) "Missing/ambiguous PARAM member $table"

    $p=[Andre.Formats.Param]::ReadIgnoreCompression($members[0].Bytes)

    $empty=$p.Rows.Count-eq0

    if($empty){

        # Reuse the validated NR CLI empty-table header policy. Andre's offset

        # type reader has no first-row data offset when the table is empty.

        $physical=[SoulsFormats.PARAM]::ReadIgnoreCompression($members[0].Bytes)

        Need ($physical.Rows.Count-eq0-and$physical.BigEndian-eq$p.BigEndian-and[byte]$physical.Format2D-eq[byte]$p.Format2D-and[byte]$physical.Format2E-eq[byte]$p.Format2E-and$physical.ParamdefDataVersion-eq$p.ParamdefDataVersion-and$physical.ParamdefFormatVersion-eq$p.ParamdefFormatVersion-and$physical.Unk06-eq$p.Unk06-and-not[string]::IsNullOrWhiteSpace($physical.ParamType)) "Empty PARAM physical header is inconsistent: $table"

        Need ([string]::IsNullOrEmpty($p.ParamType)-or$p.ParamType-ceq$physical.ParamType) "Empty PARAM type readers disagree: $table"

        $p.ParamType=$physical.ParamType

    }

    $cacheKey=if($empty){"$($p.ParamType)|EMPTY"}else{"$($p.ParamType)|$($p.RowSize)"}

    if(-not$script:defs.ContainsKey($cacheKey)){

        $schemaRoots=@(

            (Join-Path $request.projectRoot 'tools\Nightreign-Regulation-CLI\dist\win-x64\schemas\NR\Defs'),

            (Join-Path $request.projectRoot 'tools\WitchyBND-3.0.1.0\Assets\Paramdex\NR\Defs')

        )

        $candidates=@($p.ParamType,$table,($table -replace '_(PC|Pc|NPC|Npc|enemy|map)$','')) | Select-Object -Unique

        # NR ships this exact physical table under a different maintained schema filename.

        if($table-ceq'WwiseValueToStrParam_BgmBossChrIdConv'-and$p.ParamType-ceq'EVENT_BGM_BOSSCHRID_CONVERT_PARAM_ST'-and$p.RowSize-eq40){$candidates+='WwiseValueToStrParam_BgmEnemyType'}

        if($p.ParamType-ceq'WWISE_VALUE_TO_STR_CONVERT_PARAM_ST'-and$p.RowSize-eq36){$candidates+='WwiseValueToStrParam'}

        $lastError=$null

        foreach($schemaRoot in $schemaRoots){

            foreach($candidate in $candidates){

                $schema=Join-Path $schemaRoot ($candidate+'.xml')

                if(-not[IO.File]::Exists($schema)){continue}

                $def=[SoulsFormats.PARAMDEF]::XmlDeserialize($schema,$true)

                if($def.ParamType-cne$p.ParamType){continue}

                $trial=if($empty){New-CompatibleEmptyParam $p $def ([uint64]$binder.Version)}else{[Andre.Formats.Param]::ReadIgnoreCompression($members[0].Bytes)}

                try{

                    if(-not$empty){$trial.ApplyParamdef($def,[uint64]$binder.Version,$table)}

                    $script:defs[$cacheKey]=$def

                    $p=$trial

                    break

                }catch{$lastError=$_.Exception.Message}

            }

            if($script:defs.ContainsKey($cacheKey)){break}

        }

        $detail=if($lastError){" Last error: $lastError"}else{''}

        Need ($script:defs.ContainsKey($cacheKey)) "Missing compatible PARAMDEF $($p.ParamType) rowSize=$($p.RowSize).$detail"

    }else{

        if($empty){$p=New-CompatibleEmptyParam $p $script:defs[$cacheKey] ([uint64]$binder.Version)}else{$p.ApplyParamdef($script:defs[$cacheKey],[uint64]$binder.Version,$table)}

    }

    $columns=@{};foreach($column in $p.Columns){$columns[$column.Def.InternalName]=$column}

    $rowIndex=@{}

    foreach($r in $p.Rows){$keyId=[long]$r.ID;if(-not$rowIndex.ContainsKey($keyId)){$rowIndex[$keyId]=[Collections.Generic.List[object]]::new()};$rowIndex[$keyId].Add($r)}

    $record=@{param=$p;member=$members[0];columns=$columns;rows=$rowIndex;changed=$false}

    $script:params[$key]=$record;return $record

}



function Param-Row($record,[long]$id,[int]$occurrence){

    if(-not$record.rows.ContainsKey($id)){return $null}

    $rows=$record.rows[$id]

    if($occurrence-ge $rows.Count){return $null};return $rows[$occurrence]

}



function Apply-Params {

    $lib=Value $request 'paramLibraryDirectory'

    if(-not $lib){

        # Resolve one complete local assembly set, never mix library versions.

        foreach($relative in @('tools/Nightreign-Regulation-CLI/src/Nightreign.Regulation.Cli/bin/Release/net10.0','tools/Smithbox-2.2.4/win-x64')){

            $candidate=Join-Path $request.projectRoot $relative

            $complete=$true

            foreach($name in @('Andre.SoulsFormats.dll','Andre.Core.dll','Andre.Formats.dll')){if(-not[IO.File]::Exists((Join-Path $candidate $name))){$complete=$false;break}}

            if($complete){$lib=$candidate;break}

        }

        Need ([bool]$lib) 'No complete offline PARAM assembly set is available'

    }

    foreach($dll in 'Andre.SoulsFormats.dll','Andre.Core.dll','Andre.Formats.dll'){Add-Type -Path (Join-Path $lib $dll)}

    $binder=Get-Regulation $request.targetFile

    $exactCellPatches=[Collections.Generic.List[object]]::new()

    $exactCellWrite=$true

    $original=@{};foreach($member in $binder.Files){$original["$($member.ID)|$($member.Name)"]=HashBytes $member.Bytes}

    foreach($task in $request.tasks){

        if([bool](Value $task.spec 'assertionOnly' $false)){$exactCellWrite=$false}

        foreach($rowSpec in $task.spec.rows){

            $rawOperation=[string](Value $rowSpec 'operation' 'added')

            if($rawOperation.ToUpperInvariant()-notin@('PATCH','MODIFIED')){$exactCellWrite=$false}

            if([int](Value $rowSpec 'occurrence' 0)-ne0){$exactCellWrite=$false}

            foreach($advancedKey in @('selector','requires','nameAfter','expectedRowName','allowedOccurrences','afterFields','donor','sourceRowId')){

                if($null-ne(Value $rowSpec $advancedKey)){$exactCellWrite=$false}

            }

            $table=[string]$rowSpec.table;$id=[long]$rowSpec.rowId;$occ=[int](Value $rowSpec 'occurrence' 0)

            $record=Get-Param $binder $table $request.targetFile;$p=$record.param

            if($record.rows.ContainsKey($id)-and$record.rows[$id].Count-ne1){$exactCellWrite=$false}

            $row=Param-Row $record $id $occ;$kind=[string](Value $rowSpec 'operation' 'added')

            if($kind-eq'assertAbsent'){

                if(-not[bool](Value $task.spec 'assertionOnly' $false)){Conflict $task "$table/$id/exists" $false 'non-assertion batch' $false 'ASSERT_ABSENT_REQUIRES_ASSERTION_ONLY';continue}

                $count=if($record.rows.ContainsKey($id)){$record.rows[$id].Count}else{0}

                $absentCounts=@(Value $rowSpec 'allowedOccurrences' @())

                if($occ-ne 0-or$absentCounts.Count-ne 1-or[int]$absentCounts[0]-ne 0-or@(Value $rowSpec 'fields' @()).Count-gt 0){Conflict $task "$table/$id/exists" $false 'invalid absent-row guard' $false 'INVALID_ASSERT_ABSENT_CONTRACT';continue}

                if($count-eq 0){$script:reused++}else{Conflict $task "$table/$id/exists" $false $true $false 'PARAM_ROW_GROUP_MUST_BE_ABSENT' @{actualOccurrences=$count}}

                continue

            }

            $allowedOccurrences=Value $rowSpec 'allowedOccurrences'

            if($null-ne$allowedOccurrences){

                $count=if($record.rows.ContainsKey($id)){$record.rows[$id].Count}else{0}

                $acceptedAddedRow=Test-ParamAcceptedAddedOccurrence ([bool]$request.inspectOnly) $kind $occ ([int[]]@($allowedOccurrences)) $count ([bool](Value $rowSpec 'selector')) ([bool](Value $task.spec 'assertionOnly' $false))
                if($count-notin@($allowedOccurrences)-and-not$acceptedAddedRow){Conflict $task "$table/$id/occurrences" $allowedOccurrences $count 'declared occurrence count' 'ROW_OCCURRENCE_CONFLICT';continue}

            }

            $selector=Value $rowSpec 'selector'

            $implicitRemoval=$kind-eq'removeMatching'-and$null-eq$rowSpec.PSObject.Properties['fields']

            $removalFields=if($implicitRemoval){@(Complete-RemovalFields $rowSpec $record $selector)}else{@(Value $rowSpec 'fields' @())}

            if($selector){

                $matches=@(foreach($r in @($record.rows[$id])){if($null-eq$r){continue};$ok=$true;foreach($field in $selector.PSObject.Properties){Need ($record.columns.ContainsKey($field.Name)) "Unknown selector $table/$($field.Name)";if(-not(SameField $record.columns[$field.Name] $r $field.Value)){$ok=$false;break}};if($ok){$r}})

                if($matches.Count-eq 1){$row=$matches[0]}

                elseif($matches.Count-eq 0-and$kind-eq'removeMatching'){$script:reused++;continue}

                elseif($matches.Count-eq 0-and$kind.ToUpperInvariant()-in@('ADDED','ADD','UPSERT')){$row=$null;$occ=if($record.rows.ContainsKey($id)){$record.rows[$id].Count}else{0}}

                else{Conflict $task "$table/$id/selector" 1 $matches.Count $selector 'ROW_SELECTOR_CONFLICT';continue}

            }

            $expectedRowName=Value $rowSpec 'expectedRowName'

            if($null-ne$expectedRowName-and$null-ne$row-and$row.Name-cne$expectedRowName){Conflict $task "$table/$id/$occ/name" $expectedRowName $row.Name 'declared semantic identity' 'ROW_NAME_CONFLICT';continue}

            if($kind-eq'cloneMatching'){

                $sourceId=[long]$rowSpec.sourceRowId;$sourceSelector=$rowSpec.sourceSelector

                $targetSelector=@{};foreach($f in $sourceSelector.PSObject.Properties){$targetSelector[$f.Name]=$f.Value};foreach($f in $rowSpec.overrides.PSObject.Properties){$targetSelector[$f.Name]=$f.Value}

                $already=@(foreach($r in @($record.rows[$id])){if($null-eq$r){continue};$ok=$true;foreach($f in $targetSelector.GetEnumerator()){if(-not(SameField $record.columns[$f.Key] $r $f.Value)){$ok=$false;break}};if($ok){$r}})

                if($already.Count-eq 1){$script:reused++;continue}

                if($already.Count-gt 1){Conflict $task "$table/$id/clone" 1 $already.Count $targetSelector 'ROW_SELECTOR_CONFLICT';continue}

                $donorRows=@(foreach($r in @($record.rows[$sourceId])){if($null-eq$r){continue};$ok=$true;foreach($f in $sourceSelector.PSObject.Properties){if(-not(SameField $record.columns[$f.Name] $r $f.Value)){$ok=$false;break}};if($ok){$r}})

                if($donorRows.Count-ne 1){Conflict $task "$table/$sourceId/clone-source" 1 $donorRows.Count $sourceSelector 'ROW_SELECTOR_CONFLICT';continue}

                $copy=[Andre.Formats.Param+Row]::new($donorRows[0],$p);$copy.ID=[int]$id

                if(Value $rowSpec 'afterName'){$copy.Name=[string]$rowSpec.afterName}

                foreach($f in $rowSpec.overrides.PSObject.Properties){$column=$record.columns[$f.Name];$column.SetValue($copy,(Typed $f.Value $column.ValueType))}

                $p.Rows.Add($copy);if(-not$record.rows.ContainsKey($id)){$record.rows[$id]=[Collections.Generic.List[object]]::new()};$record.rows[$id].Add($copy);$record.changed=$true;$script:applied++;continue

            }

            if($kind-eq'removeMatching'){$kind='removed'}

            $kind=switch($kind.ToUpperInvariant()){'ADD'{'added'} 'UPSERT'{'added'} 'PATCH'{'modified'} 'REMOVE'{'removed'} default{$kind}}

            $unit="$table/$id/$occ"

            # An absent removal is already satisfied. Its before-row guards

            # cannot be read after deletion; live rows still validate below.

            if($kind-eq'removed'-and$null-eq$row){$script:reused++;continue}

            $requirements=Value $rowSpec 'requires'

            if($requirements){

                $ok=$null-ne$row

                foreach($guard in $requirements.PSObject.Properties){if($null-eq$row-or-not(SameField $record.columns[$guard.Name] $row $guard.Value)){$ok=$false;Conflict $task "$unit/$($guard.Name)" $guard.Value $(if($row){$record.columns[$guard.Name].GetValue($row)}else{$null}) 'dependency invariant' 'PARAM_DEPENDENCY_CONFLICT'}}

                if(-not$ok){continue}

            }

            if($kind-eq'added'){

                $afterFields=Value $rowSpec 'afterFields'

                if($null-ne$afterFields){

                    Need (-not(Value $rowSpec 'donor')) "Full afterFields and donor are mutually exclusive: $unit"

                    $fieldNames=@($afterFields.PSObject.Properties.Name)

                    Need ($fieldNames.Count-eq$record.columns.Count-and@($fieldNames|Where-Object {-not$record.columns.ContainsKey($_)}).Count-eq0) "Full afterFields must match every PARAMDEF column exactly: $unit"

                    $templateId=Value $rowSpec 'templateRowId'

                    $sourceRow=if($null-ne$templateId){Param-Row $record ([long]$templateId) ([int](Value $rowSpec 'templateOccurrence' 0))}elseif($p.Rows.Count){$p.Rows[0]}else{$null}

                    Need ($null-ne$sourceRow) "Missing target layout template for full afterFields: $unit"

                }else{

                    $donorPath=[string](Value $rowSpec 'donor' (Value $task.file 'accepted'))

                    Need (-not[string]::IsNullOrWhiteSpace($donorPath)) "Missing exact row donor $unit"

                    $donorPath=Resolve-Reference $task $donorPath

                    $sourceRecord=Get-Param (Get-Regulation $donorPath) (Value $rowSpec 'donorTable' $table) $donorPath

                    $sourceRow=Param-Row $sourceRecord ([long](Value $rowSpec 'donorRowId' $id)) ([int](Value $rowSpec 'donorOccurrence' (Value $rowSpec 'occurrence' 0)))

                    Need ($null-ne $sourceRow) "Missing donor row $unit"

                    Need ($sourceRecord.param.RowSize-eq $p.RowSize) "PARAM row layout changed: $unit"

                }

                # An existing row needs a read-only comparison, not another

                # allocation in the receiving table's backing store. Compare

                # the complete typed desired values, including all overrides.

                $sameSchema=$null-ne$afterFields-or($sourceRecord.param.ParamType-ceq$p.ParamType-and$sourceRecord.columns.Count-eq$record.columns.Count-and@($record.columns.Keys|Where-Object {-not$sourceRecord.columns.ContainsKey($_)}).Count-eq0)

                if($null-ne$row-and$sameSchema){

                    $overrides=@{}

                    foreach($field in @(Value $rowSpec 'fields' @())){

                        Need ($record.columns.ContainsKey([string]$field.field)) "Unknown PARAM field $unit/$($field.field)"

                        $overrides[[string]$field.field]=$field.after

                    }

                    $same=$true

                    foreach($column in $p.Columns){

                        $fieldName=[string]$column.Def.InternalName

                        if($overrides.ContainsKey($fieldName)){$equal=SameField $column $row $overrides[$fieldName]}

                        elseif($null-ne$afterFields){$equal=SameField $column $row $afterFields.$fieldName}

                        elseif($table-ceq'Magic'-and$fieldName-ceq'enableSparringGrounds'){$equal=SameField $column $row 0}

                        else{$equal=Equal ($column.GetValue($row)) ($sourceRecord.columns[$fieldName].GetValue($sourceRow))}

                        if(-not$equal){$same=$false;break}

                    }

                    foreach($field in @(Value $rowSpec 'fields' @())){if(-not(SameField $record.columns[[string]$field.field] $row $field.after)){$same=$false}}

                    if($same){

                        if($selector){foreach($field in $selector.PSObject.Properties){Need (SameField $record.columns[$field.Name] $row $field.Value) "Added row does not satisfy its semantic selector: $unit/$($field.Name)"}}

                        $script:reused++

                    }else{Conflict $task $unit 'absent or same owned row' 'different row' 'accepted row' 'ROW_ID_CONFLICT'}

                    continue

                }

                $copy=[Andre.Formats.Param+Row]::new($sourceRow,$p)

                $copy.ID=[int]$id

                if($null-ne$afterFields){foreach($field in $afterFields.PSObject.Properties){$column=$record.columns[$field.Name];$column.SetValue($copy,(Typed $field.Value $column.ValueType))}}

                $name=Value $rowSpec 'afterName' (Value $rowSpec 'nameAfter' (Value $rowSpec 'name'))

                if($null-ne $name){$copy.Name=[string]$name}

                # A donor's training flag is an optional default. Explicit fields

                # below are authoritative and must never be reset afterwards.

                if($null-eq$afterFields-and$table-ceq'Magic'-and$record.columns.ContainsKey('enableSparringGrounds')){$column=$record.columns['enableSparringGrounds'];$column.SetValue($copy,(Typed 0 $column.ValueType))}

                foreach($field in @(Value $rowSpec 'fields' @())){

                    Need ($record.columns.ContainsKey([string]$field.field)) "Unknown PARAM field $unit/$($field.field)"

                    $column=$record.columns[[string]$field.field]

                    if(-not(SameField $column $copy $field.after)){$column.SetValue($copy,(Typed $field.after $column.ValueType))}

                }

                # Independent contract assertions catch normalization or future

                # adapters silently overriding requested values before sealing.

                foreach($field in @(Value $rowSpec 'fields' @())){Need (SameField $record.columns[[string]$field.field] $copy $field.after) "PARAM explicit after-value lost: $unit/$($field.field)"}

                if($selector){foreach($field in $selector.PSObject.Properties){Need (SameField $record.columns[$field.Name] $copy $field.Value) "Added row does not satisfy its semantic selector: $unit/$($field.Name)"}}

                if($null-ne $row){

                    $same=$true

                    foreach($column in $p.Columns){if(-not(Equal ($column.GetValue($row)) ($column.GetValue($copy)))){$same=$false;break}}

                    if($same){$script:reused++}else{Conflict $task $unit 'absent or same owned row' 'different row' 'accepted row' 'ROW_ID_CONFLICT'}

                }else{

                    $existingCount=if($record.rows.ContainsKey($id)){$record.rows[$id].Count}else{0}

                    if($existingCount-ne $occ){Conflict $task $unit $occ $existingCount 'exact occurrence' 'ROW_OCCURRENCE_CONFLICT';continue}

                    $p.Rows.Add($copy);if(-not$record.rows.ContainsKey($id)){$record.rows[$id]=[Collections.Generic.List[object]]::new()};$record.rows[$id].Add($copy);$record.changed=$true;$script:applied++

                }

            }elseif($kind-eq'modified'){

                if($null-eq $row){Conflict $task $unit 'existing row' $null 'field patch';continue}

                foreach($field in $rowSpec.fields){

                    Need ($record.columns.ContainsKey([string]$field.field)) "Unknown PARAM field $unit/$($field.field)"

                    $column=$record.columns[[string]$field.field]

                    if(SameField $column $row $field.after){$script:reused++;continue}

                    $preimageMatch=SameField $column $row $field.before

                    foreach($preimage in @(Value $field 'acceptedPreimages' @())){if(SameField $column $row $preimage){$preimageMatch=$true}}

                    if(-not$preimageMatch){Conflict $task "$unit/$($field.field)" $field.before ($column.GetValue($row)) $field.after;continue}

                    if([bool](Value $task.spec 'assertionOnly' $false)){$script:reused++;continue}

                    $actualBefore=$column.GetValue($row)

                    if($exactCellWrite){

                        if($actualBefore-is[byte[]]-or$field.after-is[array]-or$field.after-is[Collections.IDictionary]-or$field.after-is[Management.Automation.PSCustomObject]){$exactCellWrite=$false}

                        else{$exactCellPatches.Add([ordered]@{param=$table;rowId=$id;field=[string]$field.field;expected=$actualBefore;value=$field.after})}

                    }

                    $column.SetValue($row,(Typed $field.after $column.ValueType));$record.changed=$true;$script:applied++

                }

                if($null-ne$rowSpec.PSObject.Properties['nameAfter']){

                    if($row.Name-ceq$rowSpec.nameAfter){$script:reused++}

                    elseif($row.Name-ceq$rowSpec.nameBefore){$row.Name=$rowSpec.nameAfter;$record.changed=$true;$script:applied++}

                    else{Conflict $task "$unit/name" $rowSpec.nameBefore $row.Name $rowSpec.nameAfter 'ROW_NAME_CONFLICT'}

                }

            }elseif($kind-eq'removed'){

                Need ($implicitRemoval-or$null-ne$rowSpec.PSObject.Properties['fields']) "PARAM removal requires explicit fields or a complete removeMatching selector: $unit"

                $ok=$true

                foreach($field in $removalFields){Need ($record.columns.ContainsKey([string]$field.field)) "Unknown PARAM removal field $unit/$($field.field)";$column=$record.columns[[string]$field.field];if(-not(SameField $column $row $field.before)){$ok=$false;Conflict $task "$unit/$($field.field)" $field.before ($column.GetValue($row)) $null}}

                if($ok){

                    [void]$p.Rows.Remove($row);[void]$record.rows[$id].Remove($row);$record.changed=$true;$script:applied++

                }

            }else{throw "Unsupported PARAM operation $kind"}

        }

    }

    # Optional exact duplicate-row ordering is a permutation, never a donor

    # overwrite. Match every field and name and consume each target row once.

    $orderedGroups=[Collections.Generic.HashSet[string]]::new()

    foreach($task in $request.tasks){foreach($rowSpec in $task.spec.rows){

        $order=Value $rowSpec 'duplicateOrder'

        if($null-eq$order){continue}

        $table=[string]$rowSpec.table;$id=[long]$rowSpec.rowId

        if(-not$orderedGroups.Add("$table/$id")){continue}

        $exactCellWrite=$false

        $record=Get-Param $binder $table $request.targetFile

        $donorPath=Resolve-Reference $task ([string]$order.donor)

        $donor=Get-Param (Get-Regulation $donorPath) $table $donorPath

        Need ($record.rows.ContainsKey($id)-and$donor.rows.ContainsKey($id)) 'Missing duplicate ordering group'

        $current=@($record.rows[$id]);$desired=@($donor.rows[$id])

        Need ($current.Count-eq$desired.Count-and$current.Count-eq[int]$order.expectedCount) 'Duplicate ordering count differs'

        $used=[Collections.Generic.HashSet[int]]::new();$permutation=[Collections.Generic.List[object]]::new()

        foreach($wanted in $desired){

            $found=-1

            for($j=0;$j-lt$current.Count;$j++){

                if($used.Contains($j)-or$current[$j].Name-cne$wanted.Name){continue}

                $same=$true

                foreach($column in $record.param.Columns){

                    $other=$donor.columns[$column.Def.InternalName]

                    if($null-eq$other-or-not(Equal ($column.GetValue($current[$j])) ($other.GetValue($wanted)))){$same=$false;break}

                }

                if($same){$found=$j;break}

            }

            Need ($found-ge0) 'Duplicate ordering donor changes row content; permutation refused'

            [void]$used.Add($found);$permutation.Add($current[$found])

        }

        $changed=$false

        for($j=0;$j-lt$current.Count;$j++){if(-not[object]::ReferenceEquals($current[$j],$permutation[$j])){$changed=$true;break}}

        if($changed){

            $j=0

            for($i=0;$i-lt$record.param.Rows.Count;$i++){if($record.param.Rows[$i].ID-eq$id){$record.param.Rows[$i]=$permutation[$j];$j++}}

            $record.rows[$id]=$permutation;$record.changed=$true;$script:applied++

        }else{$script:reused++}

    }}

    # Reuse the already parsed rows to expose actual final icon consumers.

    # Only additions and explicit icon-field changes participate in this check.

    $seenIcons=[Collections.Generic.HashSet[string]]::new()

    foreach($task in $request.tasks){foreach($rowSpec in $task.spec.rows){

        $table=[string]$rowSpec.table;$id=[long]$rowSpec.rowId;$record=Get-Param $binder $table $request.targetFile

        $kind=[string](Value $rowSpec 'operation' 'added')

        $names=@(Value $rowSpec 'fields' @()|ForEach-Object field|Where-Object {$_-in@('iconId','iconIdM','iconIdF')})

        if($kind.ToUpperInvariant()-in@('ADD','ADDED','UPSERT','CLONEMATCHING')){$names=@('iconId','iconIdM','iconIdF')}

        if($names.Count-eq0-or-not$record.rows.ContainsKey($id)){continue}

        $rows=@($record.rows[$id]);$selector=Value $rowSpec 'selector'

        if($kind-eq'cloneMatching'){$selector=@{};foreach($f in $rowSpec.sourceSelector.PSObject.Properties){$selector[$f.Name]=$f.Value};foreach($f in $rowSpec.overrides.PSObject.Properties){$selector[$f.Name]=$f.Value}}

        for($occ=0;$occ-lt$rows.Count;$occ++){

            if(-not$selector-and$occ-ne[int](Value $rowSpec 'occurrence' 0)){continue}

            $row=$rows[$occ];$matches=$true

            if($selector){$entries=if($selector-is[Collections.IDictionary]){$selector.GetEnumerator()|ForEach-Object {@{Name=$_.Key;Value=$_.Value}}}else{$selector.PSObject.Properties};foreach($f in $entries){if(-not(SameField $record.columns[$f.Name] $row $f.Value)){$matches=$false;break}}}

            if(-not$matches){continue}

            foreach($name in $names){if(-not$record.columns.ContainsKey($name)){continue};$value=[long]$record.columns[$name].GetValue($row)

                if($value-le0-or-not$seenIcons.Add("$table/$id/$occ/$name")){continue}

                $script:iconConsumers.Add(@{table=$table;rowId=$id;occurrence=$occ;field=$name;iconId=$value;componentId=$task.componentId;operationRefs=$task.operationRefs})

            }

        }

    }}

    if($request.inspectOnly-or$script:applied-eq 0){return}

    if($exactCellWrite){

        Need ($exactCellPatches.Count-eq$script:applied) "Exact PARAM cell patch coverage mismatch: patches=$($exactCellPatches.Count) applied=$script:applied"

        $patchTool=Join-Path $request.projectRoot 'tools\PatchParamCells\bin\Release\net8.0\PatchParamCells.exe'

        # Use the maintained regulation schema also selected by Get-Param.

        # The older Witchy Bullet definition can shrink a newer row layout.

        $paramdefDir=Join-Path $request.projectRoot 'tools\Nightreign-Regulation-CLI\dist\win-x64\schemas\NR\Defs'

        Need ([IO.File]::Exists($patchTool)) "Missing PatchParamCells tool: $patchTool"

        Need ([IO.Directory]::Exists($paramdefDir)) "Missing current NR Paramdex: $paramdefDir"

        $configPath=Join-Path $request.workRoot 'exact-param-cell-patch.json'

        $reportPath=Join-Path $request.workRoot 'exact-param-cell-patch-report.json'

        $config=[ordered]@{game='nr';input=$request.targetFile;output=$request.outputFile;paramdefDir=$paramdefDir;patches=@($exactCellPatches)}

        [IO.File]::WriteAllText($configPath,($config|ConvertTo-Json -Depth 30),[Text.UTF8Encoding]::new($false))

        $process=Start-Process -FilePath $patchTool -ArgumentList @($configPath,$reportPath) -NoNewWindow -Wait -PassThru

        Need ($process.ExitCode-eq0) "PatchParamCells failed with exit $($process.ExitCode)"

        Need ([IO.File]::Exists($reportPath)) 'PatchParamCells did not write a report'

        $patchReport=Get-Content -LiteralPath $reportPath -Raw -Encoding UTF8|ConvertFrom-Json -Depth 30

        Need ([bool]$patchReport.pass-and[bool]$patchReport.readbackVerified-and[bool]$patchReport.inputUnchanged) 'PatchParamCells readback or input-preservation check failed'

        Need (@($patchReport.patches).Count-eq$exactCellPatches.Count) 'PatchParamCells report count differs from requested exact-cell count'

        Set-ParamOutputEncoding

        $script:wroteOutput=$true

        return

    }

    foreach($entry in @($script:params.GetEnumerator()|Where-Object {$_.Key.StartsWith($request.targetFile+'|')})){

        if($entry.Value.changed){

            $p=$entry.Value.param;$ordered=@($p.Rows|Sort-Object ID -Stable);$p.Rows.Clear();foreach($row in $ordered){$p.Rows.Add($row)}

            $entry.Value.member.Bytes=$p.Write()

        }

    }

    [IO.File]::WriteAllBytes($request.outputFile,[SoulsFormats.SFUtil]::EncryptNightreignRegulation($binder,[byte[]]::new(16),$binder.Compression))

    Set-ParamOutputEncoding

    $check=[SoulsFormats.SFUtil]::DecryptNightreignRegulation($request.outputFile)

    Need ($check.Files.Count-eq $binder.Files.Count) 'PARAM output member count changed'

    for($i=0;$i-lt $binder.Files.Count;$i++){Need ((HashBytes $binder.Files[$i].Bytes)-ceq(HashBytes $check.Files[$i].Bytes)) "PARAM serialized readback differs at member $i"}

    $script:wroteOutput=$true

}

