#requires -Version 7.4
$ErrorActionPreference = 'Stop'
$sf = Join-Path $PSScriptRoot '../../../tools/EldenNR-FiveHero-ComponentKit/EmevdThreeWay/bin/Release/net8.0'
$env:Path = "$sf;$env:Path"
Add-Type -Path "$sf/SoulsFormats.dll"
function Get-EventIndex($File) {
    $evd = [SoulsFormats.EMEVD]::Read($File)
    $index = @{}
    foreach ($entry in $evd.Events) {
        if ($index.ContainsKey($entry.ID)) { throw "Duplicate event $($entry.ID) in $File" }
        $one = [SoulsFormats.EMEVD]::new($evd.Format)
        $one.Events.Add($entry)
        $index[$entry.ID] = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($one.Write()))
    }
    return $index
}
$changes = @(foreach ($file in $args) {
    $before = Get-EventIndex "$PSScriptRoot/before/$file"
    $after = Get-EventIndex "$PSScriptRoot/after/$file"
    foreach ($id in (@($before.Keys) + @($after.Keys) | Sort-Object -Unique)) {
        if ($before[$id] -ne $after[$id]) {
            [pscustomobject]@{ file=$file; eventId=$id; beforeSha256=$before[$id]; afterSha256=$after[$id] }
        }
    }
})
ConvertTo-Json -InputObject $changes -Depth 5 | Set-Content "$PSScriptRoot/event-changes.json" -Encoding utf8
