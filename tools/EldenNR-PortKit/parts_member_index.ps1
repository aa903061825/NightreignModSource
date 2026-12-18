# Read-only payload index. Called in batches by parts_member_collisions.py.
param(
    [Parameter(Mandatory)][string]$RequestFile,
    [Parameter(Mandatory)][string]$Out
)
$ErrorActionPreference = 'Stop'
$lib = Join-Path $PSScriptRoot '../BinderMergeTool/bin/Release/net8.0'
[void][Runtime.InteropServices.NativeLibrary]::Load((Join-Path $lib 'oo2core_9_win64.dll'))
Add-Type -Path (Join-Path $lib 'SoulsFormats.dll')
$request = Get-Content -LiteralPath $RequestFile -Raw -Encoding utf8 | ConvertFrom-Json
$results = [Collections.Generic.List[object]]::new()
function Member-Record($member, [string]$kind, [string]$container) {
    @{kind=$kind; name=$member.Name; container=$container; id=$member.ID;
      sha256=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($member.Bytes)).ToLowerInvariant()}
}
foreach ($path in $request.paths) {
    try {
        $members = [Collections.Generic.List[object]]::new()
        $binder = [SoulsFormats.BND4]::Read([string]$path)
        foreach ($member in $binder.Files) {
            if ($member.Name -match '\.(flver|tpf)(\.dcx)?$') {
                $members.Add((Member-Record $member $Matches[1].ToLowerInvariant() ''))
            } elseif ($member.Name -match '\.anibnd(\.dcx)?$') {
                # Do not swallow nested binder failures or hash animation clips as skeletons.
                $nested = [SoulsFormats.BND4]::Read($member.Bytes)
                foreach ($inner in $nested.Files) {
                    $leaf = $inner.Name.Replace('\','/').Split('/')[-1]
                    if ($leaf -match '^skeleton(?:_\d+)?\.hkx(\.dcx)?$') {
                        $members.Add((Member-Record $inner 'skeleton' $member.Name))
                    }
                }
            }
        }
        $results.Add(@{path=$path; members=@($members)})
    } catch {
        $results.Add(@{path=$path; error=$_.Exception.Message})
    }
}
ConvertTo-Json -InputObject @($results) -Depth 8 | Set-Content -LiteralPath $Out -Encoding utf8
