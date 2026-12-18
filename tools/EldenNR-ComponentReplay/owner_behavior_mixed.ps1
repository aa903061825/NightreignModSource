function Apply-BehaviorMixed {
    if(-not @($request.tasks | Where-Object kind -eq 'BEHAVIOR_ROUTE_RECIPE').Count) {
        Apply-Behavior
        return
    }
    $mixedReport=Join-Path $request.workRoot 'mixed-behavior-result.json'
    $mixedLog=& py -3 -B -X utf8 (Join-Path $PSScriptRoot 'behavior_route_recipe.py') --mixed-request $RequestPath --report $mixedReport 2>&1
    if(!(Test-Path -LiteralPath $mixedReport)){throw "Mixed Behavior adapter returned no report: $mixedLog"}
    $mixed=Get-Content -LiteralPath $mixedReport -Raw -Encoding utf8 | ConvertFrom-Json -Depth 100
    if($mixed.status -notin @('APPLIED','ALREADY_PRESENT','CHECKED')) {
        $problems.Add($mixed)
        return
    }
    $script:applied += [int]$mixed.applied
    $script:reused += [int]$mixed.reused
    $script:wroteOutput = [bool]$mixed.writes
    $script:resolutions.Add(@{reason='BEHAVIOR_RECIPE_TYPED_READBACK';evidence=$mixedReport;finalReadback=(Value $mixed 'finalReadback');selectorRebindings=@(Value $mixed 'selectorRebindings')})
}
