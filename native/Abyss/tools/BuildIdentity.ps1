# Content identity, not timestamps, controls native build reuse.
function Get-AbyssBuildInputs {
    param([Parameter(Mandatory)][string]$SourceRoot,[Parameter(Mandatory)][string]$AssetRoot)
    $files = [Collections.Generic.List[object]]::new()
    $extensions = @('.cpp','.c','.h','.hpp','.inc','.in','.asm','.def','.ps1')
    foreach ($folder in @('src','core','tools','third_party')) {
        foreach ($f in Get-ChildItem (Join-Path $SourceRoot $folder) -Recurse -File) {
            if ($f.Extension -in $extensions) {
                $files.Add([ordered]@{path=('source/'+[IO.Path]::GetRelativePath($SourceRoot,$f.FullName).Replace('\','/'));sha256=(Get-FileHash $f.FullName -Algorithm SHA256).Hash.ToLowerInvariant()})
            }
        }
    }
    foreach ($name in @('CMakeLists.txt','Build-Abyss.ps1')) {
        $files.Add([ordered]@{path='source/'+$name;sha256=(Get-FileHash (Join-Path $SourceRoot $name)).Hash.ToLowerInvariant()})
    }
    # Present-fixture diagnostic output is not a loaded UI asset; all real assets remain hashed.
    if (Test-Path -LiteralPath $AssetRoot -PathType Container) {
    foreach ($f in Get-ChildItem $AssetRoot -Recurse -File | Where-Object { $_.Name -ne 'present-fixture.log' }) {
        $files.Add([ordered]@{path=('assets/'+[IO.Path]::GetRelativePath($AssetRoot,$f.FullName).Replace('\','/'));sha256=(Get-FileHash $f.FullName).Hash.ToLowerInvariant()})
    }
    }
    $ordered = @($files | Sort-Object { $_.path })
    $canonical = ($ordered | ForEach-Object { $_.path+'|'+$_.sha256 }) -join "`n"
    $sha = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes($canonical))).ToLowerInvariant()
    return [ordered]@{schemaVersion=1;fingerprint=$sha;files=$ordered}
}

function Assert-AbyssBuildIdentity {
    param([Parameter(Mandatory)][string]$SourceRoot,[Parameter(Mandatory)][string]$BuildRoot)
    $record = Get-Content (Join-Path $BuildRoot 'native-build/build-provenance.json') -Raw -Encoding UTF8 | ConvertFrom-Json
    if ($record.status -ne 'PASS' -or -not $record.PSObject.Properties['inputIdentity']) { throw 'Build lacks content-bound source provenance. Rebuild through Build-Abyss.ps1.' }
    $now = Get-AbyssBuildInputs -SourceRoot $SourceRoot -AssetRoot (Join-Path $BuildRoot 'runtime-assets')
    if ($now.fingerprint -cne $record.inputIdentity.fingerprint) { throw 'Native source/assets changed after the recorded build.' }
    $dll = Join-Path $BuildRoot 'native-build/bin/EldenNR-Abyss.dll'
    $output = @($record.outputs | Where-Object { [IO.Path]::GetFileName($_.path) -eq 'EldenNR-Abyss.dll' })
    if ($output.Count -ne 1 -or (Get-FileHash $dll).Hash -ine $output[0].sha256) { throw 'DLL does not match the content-bound build.' }
    $binaryText = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($dll))
    if (-not $binaryText.Contains($now.fingerprint)) { throw 'DLL lacks the current embedded build fingerprint; stale object files are not deliverable.' }
    if ($binaryText.Contains('legacy graphics bootstrap: dummy first submission')) { throw 'DLL still contains the withdrawn dummy-queue bootstrap.' }
    return $record
}
