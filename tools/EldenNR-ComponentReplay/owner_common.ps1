function Value($object,[string]$name,$default=$null) {
    if($null-eq $object){return $default}
    if($object -is [Collections.IDictionary]){if($object.Contains($name)){return $object[$name]};return $default}
    $p=$object.PSObject.Properties[$name]
    if($null-eq $p){return $default};return $p.Value
}

function Json($value){ConvertTo-Json -InputObject $value -Depth 100 -Compress}

function HashBytes($bytes){if($bytes -isnot [byte[]]){$bytes=$bytes.ToArray()};[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([byte[]]$bytes)).ToLowerInvariant()}

function HashFile([string]$path){(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()}

function Need($condition,[string]$message){if(-not$condition){throw $message}}

function Test-InspectionOutput([string]$projectRoot,[string]$path){
    $full=[IO.Path]::GetFullPath($path)
    foreach($root in 'work'){
        $allowed=[IO.Path]::GetFullPath((Join-Path $projectRoot $root)).TrimEnd('\')+'\'
        if($full.StartsWith($allowed,[StringComparison]::OrdinalIgnoreCase)){return $true}
    }
    return $false
}

function Resolve-Reference($task,[string]$path){
    if($path.StartsWith('@component/')){$path=$path.Substring(11)}
    if([IO.Path]::IsPathFullyQualified($path)){return [IO.Path]::GetFullPath($path)}
    $result=[IO.Path]::GetFullPath((Join-Path $task.componentRoot $path))
    Need ($result.StartsWith(([IO.Path]::GetFullPath($task.componentRoot).TrimEnd('\')+'\'),[StringComparison]::OrdinalIgnoreCase)) 'Source reference escapes component'
    return $result
}

function Conflict($task,[string]$unit,$before,$current,$after,[string]$reason='TARGET_VALUE_CONFLICT',$detail=$null){
    if($problems.Count-lt 100){$record=[ordered]@{componentId=$task.componentId;unit=$unit;before=$before;current=$current;after=$after;reason=$reason};if($null-ne$detail){$record.details=$detail};$problems.Add($record)}
}

function Equal($left,$right){
    if($null-eq $left-or$null-eq $right){return $null-eq $left-and$null-eq $right}
    if($left-is[byte[]]-and$right-is[byte[]]){return [Linq.Enumerable]::SequenceEqual[byte]($left,$right)}
    return $left.Equals($right)
}

function Binder-Library {
    $lib=Join-Path $request.projectRoot 'tools\BinderMergeTool\bin\Release\net8.0'
    [void][Runtime.InteropServices.NativeLibrary]::Load((Join-Path $lib 'oo2core_9_win64.dll'))
    Add-Type -Path (Join-Path $lib 'SoulsFormats.dll')
}
