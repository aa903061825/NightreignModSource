param([Parameter(Mandatory=$true)][string]$Config,[Parameter(Mandatory=$true)][string]$Report)
$ErrorActionPreference='Stop'
$cfg=Get-Content -LiteralPath $Config -Raw | ConvertFrom-Json
$assembly=Join-Path $PSScriptRoot 'bin/Release/net10.0/Andre.SoulsFormats.dll'
Add-Type -Path $assembly
$nativeDirectory=Split-Path -Parent $assembly
[Environment]::CurrentDirectory=$nativeDirectory
$inputPath=[IO.Path]::GetFullPath($cfg.sourceMap)
$outputPath=[IO.Path]::GetFullPath($cfg.outputMap)
if($inputPath -eq $outputPath -or ((Test-Path -LiteralPath $outputPath) -and -not $cfg.overwrite)){throw 'Output must be a new separate map, or explicitly allow overwrite.'}
$map=[SoulsFormats.MSB_NR]::Read($inputPath)
$donor=[SoulsFormats.MSB_NR]::Read([string]$cfg.templateMap)
$template=@($donor.Events.Generators | Where-Object Name -eq $cfg.templateGenerator)
if($template.Count -ne 1){throw 'Need exactly one generator template.'}
if(@($map.Events.GetEntries() | Where-Object {$_.Name -eq $cfg.generatorName -or $_.EntityID -eq $cfg.generatorEntityId}).Count){throw 'Generator collision.'}
if(@($map.Regions.GetEntries() | Where-Object Name -eq $cfg.regionName).Count){throw 'Region collision.'}
if(@($map.Parts.Enemies | Where-Object Name -eq $cfg.targetPartName).Count -ne 1){throw 'Target part missing or ambiguous.'}
$regionTemplate=@($donor.Regions.GetEntries() | Where-Object Name -eq $template[0].SpawnRegionNames[0])
if($regionTemplate.Count -ne 1){throw 'Region template missing.'}
$region=$regionTemplate[0].DeepCopy()
$region.Name=[string]$cfg.regionName
$region.Position=[System.Numerics.Vector3]::new($cfg.position[0],$cfg.position[1],$cfg.position[2])
$region.Common_EntityID=[uint32]$cfg.regionEntityId
if($region.Common_PartName){throw 'Region template must not reference a donor part.'}
$gen=$template[0].DeepCopy()
$gen.Name=[string]$cfg.generatorName
$gen.EntityID=[uint32]$cfg.generatorEntityId
$gen.EventID=(@($map.Events.GetEntries() | ForEach-Object EventID | Measure-Object -Maximum).Maximum)+1
if($gen.PartName -or $gen.RegionName){throw 'Generator template must have no external common references.'}
$gen.SpawnPartNames=[string[]]::new(32);$gen.SpawnPartNames[0]=[string]$cfg.targetPartName
$gen.SpawnRegionNames=[string[]]::new(8);$gen.SpawnRegionNames[0]=$region.Name
$gen.MaxNum=1;$gen.MinGenNum=1;$gen.MaxGenNum=1;$gen.LimitNum=-1
$gen.InitialSpawnCount=0;$gen.MinInterval=1.5;$gen.MaxInterval=1.5
$expectedGen=$gen | ConvertTo-Json -Depth 60 -Compress
$expectedRegion=$region | ConvertTo-Json -Depth 60 -Compress
$baseline=$map.Write()
$map.Events.Add($gen) | Out-Null
$map.Regions.Add($region) | Out-Null
New-Item -ItemType Directory -Path (Split-Path -Parent $outputPath) -Force | Out-Null
$map.Write($outputPath)
$read=[SoulsFormats.MSB_NR]::Read($outputPath)
$actualGen=@($read.Events.Generators | Where-Object Name -eq $gen.Name)[0]
$actualRegion=@($read.Regions.GetEntries() | Where-Object Name -eq $region.Name)[0]
if(($actualGen | ConvertTo-Json -Depth 60 -Compress) -ne $expectedGen){
 $expectedGen | Set-Content -LiteralPath "$Report.expected.json"
 $actualGen | ConvertTo-Json -Depth 60 -Compress | Set-Content -LiteralPath "$Report.actual.json"
 throw 'Generator readback mismatch.'
}
if(($actualRegion | ConvertTo-Json -Depth 60 -Compress) -ne $expectedRegion){throw 'Region readback mismatch.'}
$read.Events.Generators.Remove($actualGen) | Out-Null
$regionList=$read.Regions.GetType().GetProperties() | Where-Object { $_.PropertyType.IsGenericType -and $_.PropertyType.GetGenericTypeDefinition().Name -eq 'List`1' }
$removed=$false
foreach($prop in $regionList){
 if(-not $prop.PropertyType.GenericTypeArguments[0].IsInstanceOfType($actualRegion)){continue}
 $list=$prop.GetValue($read.Regions)
 if($list.Contains($actualRegion)){$list.Remove($actualRegion) | Out-Null;$removed=$true;break}
}
if(-not $removed){throw 'Unable to strip added region for preservation check.'}
$stripped=$read.Write()
$baseHash=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($baseline))
if([Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($stripped)) -ne $baseHash){throw 'Unrelated map content changed.'}
@{status='PASS';sourceMap=$inputPath;outputMap=$outputPath;generatorEntityId=$gen.EntityID;targetPart=$cfg.targetPartName;initialSpawnCount=0;canonicalSourceRestoredAfterStripping=$true} | ConvertTo-Json | Set-Content -LiteralPath $Report -Encoding utf8
Write-Output 'PASS: generator and region roundtrip; unrelated canonical map restored.'
