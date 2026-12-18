[CmdletBinding()]param([Parameter(Mandatory)][string]$ConfigPath,[Parameter(Mandatory)][string]$ReportPath)
$ErrorActionPreference='Stop';$c=Get-Content $ConfigPath -Raw -Encoding UTF8|ConvertFrom-Json -Depth 40
$request=@{projectRoot=$c.projectRoot};$utf8=[Text.UTF8Encoding]::new($false)
. (Join-Path $c.projectRoot 'tools\EldenNR-ComponentReplay\owner_common.ps1')
. (Join-Path $c.projectRoot 'tools\EldenNR-ComponentReplay\binder_dependency_batch.ps1')
Binder-Library;$report=@();$materialRefs=@()
foreach($item in $c.textures){
 Need ((HashFile $item.source)-ceq$item.sha256) 'Stale texture source';Need (-not(Test-Path $item.output)) 'Texture output exists'
 $tpf=[SoulsFormats.TPF]::Read($item.source);$before=Json (Tpf-State $tpf);$found=@($tpf.Textures|Where-Object Name -ceq $item.beforeName);Need ($found.Count-eq1) 'Exact source texture missing/ambiguous'
 Need (@($tpf.Textures|Where-Object Name -ceq $item.afterName).Count-eq0) 'Private name occupied'
 $found[0].Name=$item.afterName;$after=Json (Tpf-State $tpf);New-Item (Split-Path $item.output) -ItemType Directory -Force|Out-Null;$tpf.Write($item.output)
 $read=[SoulsFormats.TPF]::Read($item.output);Need ((Json (Tpf-State $read))-ceq$after) 'Texture readback mismatch'
 @($read.Textures|Where-Object Name -ceq $item.afterName)[0].Name=$item.beforeName
 Need ((Json (Tpf-State $read))-ceq$before) 'Non-name texture semantics changed'
 $report+=@{kind='TPF';source=$item.source;output=$item.output;sourceSha256=$item.sha256;outputSha256=(HashFile $item.output);oldName=$item.beforeName;newName=$item.afterName;inverseMetadataAndPixelsEqual=$true}
}
foreach($item in $c.models){
 Need ((HashFile $item.source)-ceq$item.sha256) 'Stale model source';Need (-not(Test-Path $item.output)) 'Model output exists'
 $model=[SoulsFormats.FLVER2]::Read($item.source);$paths=@($model.Materials|ForEach-Object{$mat=$_;foreach($tex in $mat.Textures){@{material=$mat.Name;template=$mat.MTD;slot=$tex.Type;path=$tex.Path}}})
 # This entry is intentionally only an exact private-name copy. Refuse a
 # model needing an undeclared internal texture rewrite rather than guessing.
 foreach($p in $paths){$stem=[IO.Path]::GetFileNameWithoutExtension($p.path.Replace('/','\'));Need (-not($c.textures|Where-Object beforeName -ceq $stem)) ('Model needs explicit internal texture rewrite: '+$p.path)}
 New-Item (Split-Path $item.output) -ItemType Directory -Force|Out-Null;[IO.File]::WriteAllBytes($item.output,[IO.File]::ReadAllBytes($item.source));$check=[SoulsFormats.FLVER2]::Read($item.output)
 Need ((HashFile $item.output)-ceq$item.sha256) 'Static model bytes changed'
 $report+=@{kind='FLVER';source=$item.source;output=$item.output;sourceSha256=$item.sha256;outputSha256=(HashFile $item.output);version=$check.Header.Version;materials=$paths;sourceBytesEqual=$true}
}
@{status='PRIVATE_RESOURCE_READBACK_PASS';resources=$report;gameplayVerified=$false}|ConvertTo-Json -Depth 30|Set-Content $ReportPath -Encoding UTF8
"Private source resources written/read: $($report.Count)"
