[CmdletBinding()]
param([Parameter(Mandatory)][string]$RequestPath,[Parameter(Mandatory)][string]$ReportPath)
# Exact typed selector-option edits; uses the retained Havok serializer and structural comparator.
$ErrorActionPreference='Stop';Set-StrictMode -Version Latest
$q=Get-Content -LiteralPath $RequestPath -Raw -Encoding utf8|ConvertFrom-Json -Depth 50
$u=[Text.UTF8Encoding]::new($false);[Console]::OutputEncoding=$u
function Need($v,[string]$message){if(-not$v){throw $message}}
function HashFile([string]$p){(Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLowerInvariant()}
Need ($q.schema-eq'EldenNR.HavokSelectorOptions.v1') 'Unsupported selector-option schema'
Need ((HashFile $q.input)-ceq$q.expectedInputSha256) 'Input identity changed'
Need ((HashFile $q.registry)-ceq$q.expectedRegistrySha256) 'Registry identity changed'
Need (-not(Test-Path -LiteralPath $q.output)) 'Output already exists'
Need ([IO.Path]::GetFullPath($q.input)-cne[IO.Path]::GetFullPath($q.output)) 'Output must be separate'
$tool=Join-Path $q.projectRoot 'tools/HavokGraphMergeTool/bin/Release/net8.0'
[AppDomain]::CurrentDomain.SetData('APP_CONTEXT_BASE_DIRECTORY',$tool+'\');[Environment]::CurrentDirectory=$tool
foreach($d in @('HKLib.dll','HKLib.Reflection.dll','HKLib.Serialization.dll')){Add-Type -Path (Join-Path $tool $d)}
$asm=[Reflection.Assembly]::LoadFrom((Join-Path $tool 'HavokGraphMergeTool.dll'))
$t=$asm.GetType('CmsgOffsetWrapper',$true);$cmp=$t.GetMethod('Compare',[Reflection.BindingFlags]'Static,NonPublic');$root=$t.GetMethod('Root',[Reflection.BindingFlags]'Static,NonPublic')
$reg=[HKLib.Reflection.hk2018.HavokTypeRegistry]::Load([string]$q.registry)
function ReadGraph([string]$path){$list=[Collections.Generic.List[HKLib.hk2018.IHavokObject]]::new();foreach($o in [HKLib.Serialization.hk2018.Binary.HavokBinarySerializer]::new($reg).ReadAllObjects($path)){$list.Add($o)};return ,$list}
function CompareGraphs($a,$b){$ar=$root.Invoke($null,[object[]]@(,$a));$br=$root.Invoke($null,[object[]]@(,$b));$seen=[Collections.Generic.Dictionary[object,object]]::new([Collections.Generic.ReferenceEqualityComparer]::Instance);$reverse=[Collections.Generic.Dictionary[object,object]]::new([Collections.Generic.ReferenceEqualityComparer]::Instance);try{$null=$cmp.Invoke($null,[object[]]@($ar,$br,'graph',$seen,$reverse))}catch{throw $_.Exception.InnerException};return $seen.Count}
$objects=ReadGraph $q.input
$data=@($objects|Where-Object {$_ -is [HKLib.hk2018.hkbBehaviorGraph]})[0].m_data
$changed=[Collections.Generic.List[object]]::new();$names=[Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
foreach($c in $q.changes){
 Need ($names.Add([string]$c.name)) 'Duplicate selector edit'
 Need ($c.before-is[bool]-and$c.after-is[bool]-and$c.before-ne$c.after) 'Declare a boolean change'
 $n=@($objects|Where-Object {$_ -is [HKLib.hk2018.hkbManualSelectorGenerator] -and $_.m_name-ceq$c.name})
 Need ($n.Count-eq1) 'Selector name is missing or ambiguous';$n=$n[0]
 Need ($n.m_selectedIndexCanChangeAfterActivate-eq$c.before) 'Selector option preimage differs'
 Need ($n.m_selectedGeneratorIndex-eq0-and$null-eq$n.m_indexSelector) 'Unexpected selector initial/index producer'
 $actual=@($n.m_generators|ForEach-Object m_name)
 Need (($actual-join"`n")-ceq(@($c.expectedChildren)-join"`n")) 'Selector children differ'
 $bindings=@($n.m_variableBindingSet.m_bindings|Where-Object m_memberPath -eq 'selectedGeneratorIndex')
 Need ($bindings.Count-eq1) 'Selector binding is not unique'
 Need ($data.m_stringData.m_variableNames[$bindings[0].m_variableIndex]-ceq$c.variable) 'Wrong selector variable'
 $n.m_selectedIndexCanChangeAfterActivate=$c.after;$changed.Add(@{name=$c.name;variable=$c.variable;before=$c.before;after=$c.after;children=$actual})
}
Need ($changed.Count-gt0) 'No edits'
[IO.Directory]::CreateDirectory((Split-Path $q.output -Parent))|Out-Null
$temp=$q.output+'.selector-options.pending';Need (-not(Test-Path -LiteralPath $temp)) 'Pending output exists'
try{
 $obj=$root.Invoke($null,[object[]]@(,$objects));[HKLib.Serialization.hk2018.Binary.HavokBinarySerializer]::new($reg).Write([HKLib.hk2018.IHavokObject]$obj,$temp)
 $disk=ReadGraph $temp;$count=CompareGraphs $objects $disk
 foreach($c in $changed){$n=@($disk|Where-Object {$_ -is [HKLib.hk2018.hkbManualSelectorGenerator] -and $_.m_name-ceq$c.name})[0];Need ($n.m_selectedIndexCanChangeAfterActivate-eq$c.after) 'Readback differs';$n.m_selectedIndexCanChangeAfterActivate=$c.before}
 $original=ReadGraph $q.input;$null=CompareGraphs $original $disk
 Need ((HashFile $q.input)-ceq$q.expectedInputSha256) 'Source changed during operation'
 Move-Item -LiteralPath $temp -Destination $q.output
 $report=@{status='PASS';input=$q.input;inputSha256=$q.expectedInputSha256;output=$q.output;outputSha256=HashFile $q.output;changes=@($changed);comparedObjects=$count;onlyDeclaredOptionsChanged=$true;gameplayVerified=$false}
 [IO.Directory]::CreateDirectory((Split-Path $ReportPath -Parent))|Out-Null
 [IO.File]::WriteAllText($ReportPath,($report|ConvertTo-Json -Depth 12),$u)
 $report|ConvertTo-Json -Depth 12 -Compress
}finally{if(Test-Path -LiteralPath $temp){Remove-Item -LiteralPath $temp}}
