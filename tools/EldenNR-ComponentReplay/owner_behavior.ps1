function Apply-Behavior {
    Binder-Library
    $binder=[SoulsFormats.BND4]::Read($request.targetFile)
    $ids=@($request.tasks|ForEach-Object {$_.spec.memberId}|Sort-Object -Unique)
    Need ($ids.Count -eq 1) 'Behavior batch requires one declared graph member'
    $id=[int]$ids[0];$members=@($binder.Files|Where-Object ID -eq $id);Need ($members.Count -eq 1) 'Ambiguous target Behavior member'
    $targetGraph=Join-Path $request.workRoot 'target.hkx';[IO.File]::WriteAllBytes($targetGraph,$members[0].Bytes)
    $soteApplied=0;$soteReused=0
    $fieldTasks=@($request.tasks|Where-Object kind -eq 'BEHAVIOR_FIELDS')
    foreach($task in $fieldTasks){
        foreach($op in @($task.spec.operations|Where-Object type -eq 'constant-cmsg-routes')){
            foreach($route in $op.after.node.Routes){$route.PhysicalPath=Resolve-Reference $task $route.PhysicalPath}
        }
    }
    $allFieldOperations=@($fieldTasks|ForEach-Object {$_.spec.operations})
    $constantOperations=@($allFieldOperations|Where-Object type -eq 'constant-cmsg-routes')
    $fieldOperations=@($allFieldOperations|Where-Object type -ne 'constant-cmsg-routes')
    foreach($fieldGroup in @($fieldOperations|Group-Object type)){
        $fieldWork=Join-Path $request.workRoot ('fields-'+[Guid]::NewGuid().ToString('N'));[IO.Directory]::CreateDirectory($fieldWork)|Out-Null
        $fieldTool=Join-Path $PSScriptRoot 'adapters/HavokExactCmsgDeep/bin/Release/net8.0/EldenNR-HavokExactCmsgRouteDeepTool.exe'
        $fieldRegistry=Join-Path $request.projectRoot 'tools/EldenNR-HavokExactCmsgRouteTool/bin/Release/net8.0/Res/HavokTypeRegistry20180100_Nightreign.xml'
        $fieldPolicy=Join-Path $fieldWork 'policy.json';$fieldReport=Join-Path $fieldWork 'report.json';$fieldOutput=Join-Path $fieldWork 'output.hkx'
        [IO.File]::WriteAllText($fieldPolicy,(Json @{Schema='EldenNR.HavokCmsgFields.Policy.v1';ExpectedRegistrySha256=(HashFile $fieldRegistry);ExpectedTargetSha256=(HashFile $targetGraph);Operations=@($fieldGroup.Group);InspectOnly=$false}),$utf8)
        & $fieldTool fields $fieldRegistry $targetGraph $fieldPolicy $fieldOutput $fieldReport | Out-Host
        Need ($LASTEXITCODE-eq0) 'Behavior typed field preconditions or readback failed'
        $fieldProof=Get-Content -LiteralPath $fieldReport -Raw -Encoding UTF8|ConvertFrom-Json -Depth 100
        $soteApplied+=[int]$fieldProof.applied;$soteReused+=[int]$fieldProof.reused
        if($fieldProof.writes){$targetGraph=$fieldProof.outputGraph}
    }
    foreach($task in @($request.tasks|Where-Object kind -eq 'BEHAVIOR_SOTE')){
        $soteWork=Join-Path $request.workRoot ('sote-'+[Guid]::NewGuid().ToString('N'));[IO.Directory]::CreateDirectory($soteWork)|Out-Null
        $soteRequest=Join-Path $soteWork 'request.json';$soteReport=Join-Path $soteWork 'report.json'
        [IO.File]::WriteAllText($soteRequest,(Json @{projectRoot=$request.projectRoot;task=$task;targetGraph=$targetGraph;workRoot=$soteWork}),$utf8)
        & py -3 -B -X utf8 (Join-Path $PSScriptRoot 'sote_behavior.py') $soteRequest $soteReport | Out-Host
        Need ($LASTEXITCODE-eq 0) 'SOTE Behavior helper failed'
        $sote=Get-Content -LiteralPath $soteReport -Raw -Encoding UTF8|ConvertFrom-Json -Depth 100
        if($sote.status-eq'CONFLICT'){$problems.Add($sote);return}
        $targetGraph=$sote.outputGraph;$soteApplied+=[int]$sote.applied;$soteReused+=[int]$sote.reused
    }
    $routeRoot=Join-Path $request.projectRoot 'tools\EldenNR-HavokExactCmsgRouteTool\bin\Release\net8.0'
    $tasks=[Collections.Generic.List[object]]::new();$index=0
    foreach($task in $request.tasks){
        $index++;$spec=$task.spec
        if($task.kind-in@('BEHAVIOR_SOTE','BEHAVIOR_FIELDS')){continue}
        if($task.kind -eq 'BEHAVIOR_ROUTES'){
            $payloadBinder=Value $spec 'payloadBinder'
            $replayPolicy=Value $spec 'replayPolicy'
            if($replayPolicy){
                $source=[SoulsFormats.BND4]::Read((Resolve-Reference $task $spec.sourceBaseBinder))
                $sourceMembers=@($source.Files|Where-Object ID -eq $id);Need ($sourceMembers.Count-eq 1) 'Ambiguous policy Source Base graph'
                Need ((HashBytes $sourceMembers[0].Bytes)-ceq$spec.sourceGraphSha256) 'Policy Source Base graph identity differs'
                $sourceGraph=Join-Path $request.workRoot "$index-policy-source.hkx"
                [IO.File]::WriteAllBytes($sourceGraph,$sourceMembers[0].Bytes)
                $policyPath=Resolve-Reference $task $replayPolicy
                $policy=Get-Content -LiteralPath $policyPath -Raw -Encoding UTF8|ConvertFrom-Json -Depth 100
                Need ($policy.ExpectedTargetSha256.ToLowerInvariant()-ceq$spec.sourceGraphSha256) 'Policy Source Base binding differs'
                Need (@($policy.Sources).Count-eq 0) 'Policy replay with external providers requires explicit adapter'
                $afterGraph=Join-Path $request.workRoot ("$index-policy-"+[Guid]::NewGuid().ToString('N')+'.hkx')
                $tool=Join-Path $routeRoot 'EldenNR-HavokExactCmsgRouteTool.exe'
                $registry=Join-Path $routeRoot 'Res/HavokTypeRegistry20180100_Nightreign.xml'
                & $tool patch $registry $sourceGraph $policyPath $afterGraph ($afterGraph+'.json') | Out-Host
                Need ($LASTEXITCODE-eq 0) 'Accepted Behavior policy Source Base replay failed'
                if(Value $spec 'acceptedGraphSha256'){Need ((HashFile $afterGraph)-ceq$spec.acceptedGraphSha256) 'Rebuilt accepted graph identity differs'}
            }elseif($payloadBinder){
                $donor=[SoulsFormats.BND4]::Read((Resolve-Reference $task $payloadBinder));$graphs=@($donor.Files|Where-Object ID -eq $id);Need ($graphs.Count-eq 1) 'Ambiguous Behavior route source graph'
                $afterGraph=Join-Path $request.workRoot "$index-routes-source.hkx";[IO.File]::WriteAllBytes($afterGraph,$graphs[0].Bytes)
                if(Value $spec 'acceptedGraphSha256'){Need ((HashFile $afterGraph)-ceq$spec.acceptedGraphSha256) 'Route source graph identity changed'}
            }else{$afterGraph=Resolve-Reference $task $spec.payload}
            $allowBindings=Value $spec 'allowDeepBindings' $false;$allowTriggers=Value $spec 'allowDeepTriggers' $false
            Need ($allowBindings-is[bool]-and$allowTriggers-is[bool]) 'Deep dependency permissions must be JSON booleans'
            $animationRemaps=@(Value $spec 'animationRemaps' @())
            foreach($mapping in $animationRemaps){
                $physicalPayload=Resolve-Reference $task $mapping.payload
                Need ((HashFile $physicalPayload)-ceq$mapping.acceptedPhysicalSha256) 'Declared animation remap physical payload differs'
            }
            $beforeGraph=$null;$beforePayload=Value $spec 'beforePayload'
            if($beforePayload){$beforeGraph=Resolve-Reference $task $beforePayload}
            $tasks.Add(@{componentId=$task.componentId;afterGraph=$afterGraph;beforeGraph=$beforeGraph;animationTableTail=(Value $spec 'animationTableTail');prefixes=(Value $spec 'prefixes' @());nodeCoreSelectors=(Value $spec 'nodeCoreSelectors' @{});animationRemaps=$animationRemaps;sourceReplay=(Value $spec 'sourceReplay');nodes=@(Value $spec 'nodes' @());allowDeepBindings=$allowBindings;allowDeepTriggers=$allowTriggers;insertionPolicy=(Value $spec 'insertionPolicy' 'APPEND')})
            continue
        }
        $policy=Get-Content -LiteralPath (Resolve-Reference $task $spec.policy) -Raw -Encoding UTF8|ConvertFrom-Json -Depth 100
        $paths=@{}
        foreach($side in @('source','accepted')){
            $path=Resolve-Reference $task $task.file.($side)
            $donor=[SoulsFormats.BND4]::Read($path);$graphs=@($donor.Files|Where-Object ID -eq $id);Need ($graphs.Count -eq 1) 'Ambiguous Behavior source graph'
            $destination=Join-Path $request.workRoot "$index-$side.hkx"
            $expected=if($side -eq 'source'){$spec.beforeSha256}else{$spec.acceptedSha256}
            Need ((HashBytes $graphs[0].Bytes)-ceq$expected) "Behavior $side graph identity differs"
            [IO.File]::WriteAllBytes($destination,$graphs[0].Bytes);$paths[$side]=$destination
        }
        $tasks.Add(@{componentId=$task.componentId;beforeGraph=$paths.source;afterGraph=$paths.accepted;nodes=@($policy.Nodes|ForEach-Object TargetName)})
    }
    $job=@{work=$request.workRoot;tool=(Join-Path $routeRoot 'EldenNR-HavokExactCmsgRouteTool.exe');registry=(Join-Path $routeRoot 'Res\HavokTypeRegistry20180100_Nightreign.xml');targetGraph=$targetGraph;tasks=@($tasks);inspectOnly=$request.inspectOnly}
    $job.animationTailTool=Join-Path $routeRoot 'EldenNR-HavokExactCmsgRouteTool.exe'
    if(@($tasks|Where-Object {($_.ContainsKey('allowDeepBindings')-and$_.allowDeepBindings)-or($_.ContainsKey('allowDeepTriggers')-and$_.allowDeepTriggers)}).Count){$job.tool=Join-Path $PSScriptRoot 'adapters/HavokExactCmsgDeep/bin/Release/net8.0/EldenNR-HavokExactCmsgRouteDeepTool.exe'}
    $jobPath=Join-Path $request.workRoot 'behavior-batch.json';$proofPath=Join-Path $request.workRoot 'behavior-result.json'
    [IO.File]::WriteAllText($jobPath,(Json $job),$utf8)
    if($tasks.Count){
        & py -3 -B -X utf8 (Join-Path $PSScriptRoot 'behavior_batch.py') $jobPath $proofPath | Out-Host
        Need ($LASTEXITCODE -eq 0) 'Behavior batch planning failed'
        $proof=Get-Content -LiteralPath $proofPath -Raw -Encoding UTF8|ConvertFrom-Json -Depth 100
    }else{$proof=@{status='ALREADY_PRESENT';applied=0;reused=0;outputGraph=$targetGraph}}
    $script:applied=$soteApplied+[int](Value $proof 'applied' 0);$script:reused=$soteReused+[int](Value $proof 'reused' 0)
    if($proof.status -eq 'CONFLICT'){
        foreach($problem in @(Value $proof 'conflicts' @())){$problems.Add($problem)}
        if($problems.Count -eq 0){$problems.Add($proof)}
        return
    }
    # Child-route deltas must precede constant wrappers; selector zero retains
    # the fully composed original node rather than restoring an older graph.
    if($constantOperations.Count){
        $constantWork=Join-Path $request.workRoot ('constant-'+[Guid]::NewGuid().ToString('N'))
        [IO.Directory]::CreateDirectory($constantWork)|Out-Null
        $constantRequest=Join-Path $constantWork 'request.json';$constantReport=Join-Path $constantWork 'report.json'
        $constantGraph=Value $proof 'outputGraph' $targetGraph
        [IO.File]::WriteAllText($constantRequest,(Json @{projectRoot=$request.projectRoot;workRoot=$constantWork;targetGraph=$constantGraph;operations=@($constantOperations);inspectOnly=[bool]$request.inspectOnly}),$utf8)
        & py -3 -B -X utf8 (Join-Path $PSScriptRoot 'behavior_constant_routes.py') $constantRequest $constantReport | Out-Host
        Need ($LASTEXITCODE-eq0) 'Constant-route helper execution failed'
        $constant=Get-Content -LiteralPath $constantReport -Raw -Encoding UTF8|ConvertFrom-Json -Depth 100
        if($constant.status-eq'CONFLICT'){
            foreach($problem in @($constant.conflicts)){$problems.Add($problem)}
            return
        }
        Need ($constant.status-in@('APPLIED','ALREADY_PRESENT')) 'Constant-route helper has no verified graph'
        $script:applied+=[int]$constant.applied;$script:reused+=[int]$constant.reused
        if($proof-is[Collections.IDictionary]){$proof['outputGraph']=$constant.outputGraph}else{$proof|Add-Member -NotePropertyName outputGraph -NotePropertyValue $constant.outputGraph -Force}
        if($constant.applied-gt0){$proof.status='APPLIED'}
    }
    if($request.inspectOnly-or($proof.status -eq 'ALREADY_PRESENT'-and$soteApplied-eq0)){return}
    if($proof.status-eq'ALREADY_PRESENT'){$proof=@{status='APPLIED';outputGraph=$targetGraph}}
    Need ($proof.status -eq 'APPLIED') 'Behavior batch has no verified graph'
    $members[0].Bytes=[IO.File]::ReadAllBytes($proof.outputGraph);$binder.Write($request.outputFile)
    $check=[SoulsFormats.BND4]::Read($request.outputFile)
    Need ($check.Files.Count -eq $binder.Files.Count) 'Behavior binder count differs'
    for($i=0;$i -lt $binder.Files.Count;$i++){Need ((HashBytes $check.Files[$i].Bytes)-ceq(HashBytes $binder.Files[$i].Bytes)) 'Behavior binder readback differs'}
    $script:wroteOutput=$true
}
