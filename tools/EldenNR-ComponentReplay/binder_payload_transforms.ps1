# Source-bound resource adapters. Only the declared field words, texture name or
# resource-list tokens change; all game bytes originate in the accepted source.
function Convert-RecordedMemberPayload($spec,[byte[]]$InputBytes) {
    $steps=@(Value $spec 'payloadTransforms' @())
    if(-not$steps.Count){return ,$InputBytes}
    Need ((HashBytes $InputBytes)-ceq[string]$spec.sourceSha256) 'Transformed member source fingerprint differs'
    $bytes=$InputBytes
    foreach($step in $steps){
        switch($step.type){
            'FXR_EXACT_FIELDS' {
                # Reuse the maintained typed editor; the recipe contains only
                # exact field preimages/values, never newly embedded game bytes.
                $fxr=Read-FxrIdentity $bytes
                Need ($fxr.Id-eq[int]$step.sourceFxrId-and@($step.edits).Count-gt0) 'FXR field source ID or edit list differs'
                $refsBefore=Json @($fxr.ReferenceList)
                $folder=[IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($request.outputFile))
                [IO.Directory]::CreateDirectory($folder)|Out-Null
                $token=[Guid]::NewGuid().ToString('N')
                $inputPath=Join-Path $folder "$token.fields-source.fxr"
                $outputPath=Join-Path $folder "$token.fields-result.fxr"
                $configPath=Join-Path $folder "$token.fields-config.json"
                $reportPath=Join-Path $folder "$token.fields-report.json"
                try {
                    [IO.File]::WriteAllBytes($inputPath,$bytes)
                    $config=@{source=$inputPath;output=$outputPath;expectedSourceSha256=(HashBytes $bytes);edits=@($step.edits)}
                    [IO.File]::WriteAllText($configPath,($config|ConvertTo-Json -Depth 100),[Text.UTF8Encoding]::new($false))
                    $adapter=Join-Path $request.projectRoot 'tools/EldenNR-FxrAdapter/Patch-ExactFields.mjs'
                    $log=& node $adapter $configPath $reportPath 2>&1
                    Need ($LASTEXITCODE-eq0-and[IO.File]::Exists($outputPath)) "FXR exact-field adapter failed: $log"
                    $proof=Get-Content -LiteralPath $reportPath -Raw -Encoding utf8|ConvertFrom-Json
                    Need ($proof.status-eq'PASS'-and$proof.freshReadback-and$proof.allUnselectedSemanticsPreserved) 'FXR exact-field semantic readback failed'
                    $bytes=[IO.File]::ReadAllBytes($outputPath);$check=Read-FxrIdentity $bytes
                    Need ($check.Id-eq$fxr.Id-and(Json @($check.ReferenceList))-ceq$refsBefore-and(HashBytes $bytes)-ceq$step.acceptedSha256) 'FXR field output ID, resource references or exact result differs'
                } finally {
                    foreach($temporary in @($inputPath,$outputPath,$configPath,$reportPath)){if([IO.File]::Exists($temporary)){[IO.File]::Delete($temporary)}}
                }
            }
            'FXR_SCALE_TRANSFORM' {
                Need ([double]$step.factor-gt0-and[double]::IsFinite([double]$step.factor)) 'Invalid FXR scale factor'
                $fxr=Read-FxrIdentity $bytes
                Need ($fxr.Id-eq[int]$step.sourceFxrId) 'FXR scale source ID differs'
                $refsBefore=Json @($fxr.ReferenceList)
                $folder=[IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($request.outputFile))
                [IO.Directory]::CreateDirectory($folder)|Out-Null
                $token=[Guid]::NewGuid().ToString('N');$inputPath=Join-Path $folder "$token.scale-source.fxr";$outputPath=Join-Path $folder "$token.scale-result.fxr"
                try{
                    [IO.File]::WriteAllBytes($inputPath,$bytes)
                    $adapter=Join-Path $request.projectRoot 'tools/EldenNR-ComponentReplay/adapters/legacy_incant_glyph_scale.mjs'
                    $factor=([double]$step.factor).ToString('R',[Globalization.CultureInfo]::InvariantCulture)
                    $log=& node $adapter $inputPath $outputPath $factor (HashBytes $bytes) ([string]$step.acceptedSha256) 2>&1
                    Need ($LASTEXITCODE-eq0-and[IO.File]::Exists($outputPath)) "FXR scale adapter failed: $log"
                    $bytes=[IO.File]::ReadAllBytes($outputPath);$check=Read-FxrIdentity $bytes
                    Need ($check.Id-eq$fxr.Id-and(Json @($check.ReferenceList))-ceq$refsBefore-and(HashBytes $bytes)-ceq$step.acceptedSha256) 'FXR scale NR typed identity/reference readback differs'
                }finally{
                    if([IO.File]::Exists($inputPath)){[IO.File]::Delete($inputPath)}
                    if([IO.File]::Exists($outputPath)){[IO.File]::Delete($outputPath)}
                }
            }
            'TAE_SOUND129_IDS' {
                $tae=[SoulsFormats.TAE]::Read($bytes);$baseline=$tae.Write();$restore=@()
                Need (-not$tae.BigEndian-and@($step.operations).Count-gt0) 'Sound129 remap requires little-endian NR TAE and explicit events'
                foreach($op in $step.operations){
                    $actions=@($tae.Animations|Where-Object ID -eq $op.actionId)
                    Need ($actions.Count-eq1-and$op.eventIndex-ge0-and$op.eventIndex-lt$actions[0].Events.Count) 'Sound129 action/event selector differs'
                    $event=$actions[0].Events[[int]$op.eventIndex];$parameters=[byte[]]$event.GetParameterBytes($false)
                    Need ($event.Type-eq129-and$parameters.Length-eq32-and[BitConverter]::ToInt32($parameters,0)-eq5-and$parameters[28]-eq255) 'Only absolute SFX SoundID in NR Type129 is supported'
                    Need ((HashBytes $parameters)-ceq$op.parameterSha256-and[BitConverter]::ToInt32($parameters,4)-eq[int]$op.before) 'Sound129 parameter preimage differs'
                    Need ([int]$op.after-gt0-and[int]$op.after-le999999999) 'Invalid nine-digit SFX sound identity'
                    $restore+=@{event=$event;parameters=[byte[]]$parameters.Clone()}
                    [Array]::Copy([BitConverter]::GetBytes([int]$op.after),0,$parameters,4,4);$event.SetParameterBytes($false,$parameters)
                }
                $bytes=$tae.Write();$check=[SoulsFormats.TAE]::Read($bytes)
                foreach($op in $step.operations){$action=@($check.Animations|Where-Object ID -eq $op.actionId)[0];$p=$action.Events[[int]$op.eventIndex].GetParameterBytes($false);Need ([BitConverter]::ToInt32($p,4)-eq[int]$op.after) 'Sound129 serialized ID differs'}
                foreach($r in $restore){$r.event.SetParameterBytes($false,$r.parameters)}
                Need ((HashBytes $tae.Write())-ceq(HashBytes $baseline)) 'Sound129 remap changed undeclared TAE data'
            }
            'TAE_HEADER_ID' {
                $tae=[SoulsFormats.TAE]::Read($bytes);$baseline=$tae.Write()
                Need ($tae.ID-eq[int]$step.before-and[int]$step.after-ge0-and[int]$step.after-ne[int]$step.before) 'TAE header ID preimage or target differs'
                $tae.ID=[int]$step.after;$bytes=$tae.Write();$check=[SoulsFormats.TAE]::Read($bytes)
                Need ($check.ID-eq[int]$step.after) 'TAE header ID serialized readback differs'
                $check.ID=[int]$step.before
                Need ((HashBytes $check.Write())-ceq(HashBytes $baseline)) 'TAE header remap changed action/event/import data'
            }
            'TPF_TEXTURE_RENAME' {
                $tpf=[SoulsFormats.TPF]::Read($bytes);$before=Json (Tpf-State $tpf)
                $selected=@($tpf.Textures|Where-Object Name -ceq $step.beforeName)
                Need ($selected.Count-eq1-and@($tpf.Textures|Where-Object Name -ceq $step.afterName).Count-eq0) 'Texture rename source or destination is ambiguous'
                Need ((HashBytes $selected[0].Bytes)-ceq$step.textureBytesSha256) 'Texture rename DDS fingerprint differs'
                $selected[0].Name=$step.afterName;$expected=Json (Tpf-State $tpf);$bytes=$tpf.Write();$check=[SoulsFormats.TPF]::Read($bytes)
                Need ((Json (Tpf-State $check))-ceq$expected) 'Texture rename changed undeclared texture or container metadata'
                $selected[0].Name=$step.beforeName
                Need ((Json (Tpf-State $tpf))-ceq$before) 'Texture rename changed source properties beyond its name'
            }
            'MATBIN_SAMPLER_PATHS' {
                $mat=[SoulsFormats.MATBIN]::Read($bytes);$baseline=Json $mat;$seen=@{};$undo=@()
                foreach($edit in $step.samplers){
                    $index=[int]$edit.index
                    Need ($index-ge0-and$index-lt$mat.Samplers.Count-and-not$seen.ContainsKey($index)) 'Invalid or repeated MATBIN sampler index'
                    $seen[$index]=$true;$sampler=$mat.Samplers[$index]
                    Need ($sampler.Type-ceq$edit.expectedType-and$sampler.Path-ceq$edit.beforePath) 'MATBIN sampler preimage differs'
                    $undo+=@{sampler=$sampler;path=$sampler.Path};$sampler.Path=[string]$edit.afterPath
                }
                $expected=Json $mat;$bytes=$mat.Write();$check=[SoulsFormats.MATBIN]::Read($bytes)
                Need ((Json $check)-ceq$expected) 'MATBIN sampler path readback differs'
                foreach($entry in $undo){$entry.sampler.Path=$entry.path}
                Need ((Json $mat)-ceq$baseline) 'MATBIN change escaped declared sampler paths'
            }
            'RESOURCE_LIST_TOKENS' {
                $text=[Text.UTF8Encoding]::new($false,$true).GetString($bytes)
                Need (-not$text.Contains([char]0)) 'Resource list contains NUL'
                $nl=if($text.Contains("`r`n")){"`r`n"}else{"`n"};$parts=[regex]::Split($text,'(\r\n|\n|\r)')
                foreach($line in $step.lines){
                    $modelToken=(Value $line 'role')-ceq'model-resource'
                    $pattern=if($modelToken){'^s\d+\.sib$'}else{'^[A-Za-z0-9_]+\.tif$'}
                    Need ($line.before-cmatch$pattern-and$line.after-cmatch$pattern-and$line.before-cne$line.after) 'Resource-list remap must declare exact tokens of the declared resource role'
                    $count=0;for($i=0;$i-lt$parts.Length;$i+=2){if($parts[$i]-ceq$line.before){$parts[$i]=$line.after;$count++}}
                    Need ($count-eq[int]$line.expectedOccurrences) 'Resource-list source occurrence count differs'
                }
                $text=$parts-join''
                foreach($token in @($step.requiredTokens)){
                    Need ($token-cmatch'^[A-Za-z0-9_]+\.tif$') 'Invalid required resource-list texture token'
                    if($token-cnotin$parts){if($text-and-not$text.EndsWith("`n")-and-not$text.EndsWith("`r")){$text+=$nl};$text+=$token+$nl}
                }
                $bytes=[Text.UTF8Encoding]::new($false).GetBytes($text)
            }
            'FXR_TYPED_RAW_FIELDS' {
                $fxr=Read-FxrIdentity $bytes;Need ($fxr.Id-eq[int]$step.sourceFxrId) 'FXR source runtime ID differs'
                $serializer=[Xml.Serialization.XmlSerializer]::new([SoulsFormats.FXR3])
                $sw=[IO.StringWriter]::new([Globalization.CultureInfo]::InvariantCulture);$serializer.Serialize($sw,$fxr);$xml=[xml]$sw.ToString();$sw.Dispose();$before=$fxr.Write()
                $pairs=@()
                Need (@($step.changes).Count-gt0) 'No typed FXR edits declared'
                foreach($change in $step.changes){
                    $nodes=@($xml.SelectNodes([string]$change.xpath));Need ($nodes.Count-eq1) 'Typed FXR field path is missing or ambiguous';$node=$nodes[0]
                    $role=Value $change 'role' 'texture-a-resource';$isReference=$role-in@('fxr-runtime-id','fxr-reference-id','fxr-action-reference')
                    if($role-in@('fxr-runtime-id','fxr-reference-id')){
                        Need ($node-is[Xml.XmlElement]-and$node.InnerText-ceq[string]$change.before-and$change.kind-ceq'int') 'FXR ID element preimage differs'
                        if($role-ceq'fxr-runtime-id'){Need ($change.xpath-ceq'/FXR3/Id'-and[int]$change.before-eq[int]$step.sourceFxrId) 'Root runtime ID must identify this exact source FXR'}
                        else{Need ($node.Name-ceq'int'-and$node.ParentNode.Name-ceq'ReferenceList'-and$node.ParentNode.ParentNode.Name-ceq'FXR3') 'Not a root FXR ReferenceList entry'}
                    }else{
                    Need ($node-is[Xml.XmlAttribute]-and$node.Name-ceq'Value'-and$node.Value-ceq[string]$change.before) 'Typed FXR field preimage differs'
                    $action=$node.OwnerElement;while($action-and$action.Name-ne'Action'){$action=$action.ParentNode}
                    Need ($action-and[int]$action.GetAttribute('Id')-eq[int]$change.actionId) 'FXR action type differs'
                    $aid=[int]$change.actionId;$propertyIndex=if($aid-eq608){2}else{1}
                    if($role-ceq'fxr-action-reference'){
                        Need ($aid-eq132-and$change.kind-ceq'int'-and$node.OwnerElement.Name-ceq'Int'-and[object]::ReferenceEquals($node.OwnerElement,$action.SelectSingleNode('Fields1/*[1]'))) 'Not the exact SFXReference action field'
                    }elseif($role-ceq'model-resource'){
                        $property=$node.OwnerElement.ParentNode.ParentNode
                        Need ($aid-eq10015-and$change.kind-ceq'float'-and$node.OwnerElement.Name-ceq'Float'-and$property.Name-ceq'Property'-and$property.GetAttribute('PropertyType')-ceq'Scalar'-and$property.GetAttribute('InterpolationType')-ceq'Constant'-and[object]::ReferenceEquals($property,$action.SelectSingleNode('Properties1/Property[1]'))) 'Not the exact constant Action10015 model resource field'
                    }elseif($aid-in@(603,10012)-and$change.kind-ceq'int'){
                        Need ($role-ceq'texture-n-resource'-and$node.OwnerElement.Name-ceq'Int'-and[object]::ReferenceEquals($node.OwnerElement,$action.SelectSingleNode('Fields1/*[2]'))) 'Not the exact billboard/tracer normal-map field'
                    }elseif($aid-in@(600,603,608,10012)){
                        $property=$node.OwnerElement.ParentNode.ParentNode
                        Need ($change.kind-ceq'float'-and$node.OwnerElement.Name-ceq'Float'-and$property.Name-ceq'Property'-and$property.GetAttribute('PropertyType')-ceq'Scalar'-and$property.GetAttribute('InterpolationType')-ceq'Constant'-and[object]::ReferenceEquals($property,$action.SelectSingleNode("Properties1/Property[$propertyIndex]"))) 'Not the declared constant sprite/radial-mask texture property'
                    }elseif($aid-eq604){
                        $fieldIndex=[int](Value $change 'fieldIndex' 2)
                        Need ($fieldIndex-in@(2,3,4)-and$change.kind-ceq'int'-and$node.OwnerElement.Name-ceq'Int'-and[object]::ReferenceEquals($node.OwnerElement,$action.SelectSingleNode("Fields1/*[$fieldIndex]"))) 'Not a declared multilayer billboard texture field'
                    }else{throw 'Unsupported exact FXR resource field role'}
                    }
                    $maximum=if($isReference){[int]::MaxValue}else{16777215}
                    Need ([int]$change.before-ge0-and[int]$change.after-ge0-and[int]$change.after-le$maximum) 'Invalid exactly representable resource identifier'
                    $oldBits=if($change.kind-ceq'float'){[BitConverter]::SingleToUInt32Bits([single]$change.before)}else{[uint32]$change.before}
                    $newBits=if($change.kind-ceq'float'){[BitConverter]::SingleToUInt32Bits([single]$change.after)}else{[uint32]$change.after}
                    $pairs+=@{before=$oldBits;after=$newBits};if($node-is[Xml.XmlAttribute]){$node.Value=[string]$change.after}else{$node.InnerText=[string]$change.after}
                }
                $sr=[IO.StringReader]::new($xml.OuterXml);$desired=$serializer.Deserialize($sr);$sr.Dispose();$after=$desired.Write()
                Need ($before.Length-eq$after.Length-and$before.Length%4-eq0) 'Fixed-width FXR edits changed structural serialization layout'
                $words=@()
                for($i=0;$i-lt$before.Length;$i+=4){$old=[BitConverter]::ToUInt32($before,$i);$new=[BitConverter]::ToUInt32($after,$i);if($old-eq$new){continue}
                    Need (@($pairs|Where-Object {$_.before-eq$old-and$_.after-eq$new}).Count-gt0) 'FXR serializer changed an undeclared field word'
                    Need ($i+4-le$bytes.Length-and[BitConverter]::ToUInt32($bytes,$i)-eq$old) 'Raw FXR field does not match the structural offset'
                    $words+=@{offset=$i;after=$new}
                }
                Need ($words.Count-eq@($step.changes).Count) 'Typed FXR field and physical word counts differ'
                $rewritten=[byte[]]$bytes.Clone();foreach($word in $words){[Array]::Copy([BitConverter]::GetBytes([uint32]$word.after),0,$rewritten,[int]$word.offset,4)}
                $check=Read-FxrIdentity $rewritten;$sw=[IO.StringWriter]::new([Globalization.CultureInfo]::InvariantCulture);$serializer.Serialize($sw,$check);$readback=[xml]$sw.ToString();$sw.Dispose()
                Need ($readback.OuterXml-ceq$xml.OuterXml) 'Raw-preserving FXR rewrite changed the intended typed graph'
                $bytes=$rewritten
            }
            'FLVER_TEXTURE_PATHS' {
                $model=[SoulsFormats.FLVER2]::Read($bytes);$before=$model.Write()
                Need (@($step.paths).Count-gt0) 'No FLVER texture path changes declared'
                foreach($path in $step.paths){
                    $mi=[int]$path.material;$ti=[int]$path.texture
                    Need ($mi-ge0-and$mi-lt$model.Materials.Count-and$ti-ge0-and$ti-lt$model.Materials[$mi].Textures.Count) 'FLVER texture selector outside the model'
                    $texture=$model.Materials[$mi].Textures[$ti]
                    Need ($texture.Path-ceq$path.before-and$path.before.Length-eq$path.after.Length) 'FLVER exact same-length texture path preimage differs'
                    Need ([IO.Path]::GetFileNameWithoutExtension($path.before.Replace('\','/'))-cmatch'^s\d+_[anm]$'-and[IO.Path]::GetFileNameWithoutExtension($path.after.Replace('\','/'))-cmatch'^s\d+_[anm]$') 'Unsupported explicit FLVER texture filename'
                    $texture.Path=$path.after
                }
                $after=$model.Write();Need ($before.Length-eq$after.Length) 'Same-length FLVER texture names changed the serialized layout'
                $rewritten=[byte[]]$bytes.Clone();$changed=0
                for($i=0;$i-lt$before.Length;$i++){if($before[$i]-eq$after[$i]){continue};Need ($i-lt$bytes.Length-and$bytes[$i]-eq$before[$i]) 'FLVER raw source differs at a typed texture-name edit';$rewritten[$i]=$after[$i];$changed++}
                Need ($changed-gt0) 'FLVER texture path adapter made no change'
                $check=[SoulsFormats.FLVER2]::Read($rewritten)
                Need ((HashBytes $check.Write())-ceq(HashBytes $after)) 'FLVER complete typed readback differs after raw-preserving texture path edits'
                $bytes=$rewritten
            }
            default {throw "Unsupported source-bound resource transform $($step.type)"}
        }
    }
    return ,$bytes
}
