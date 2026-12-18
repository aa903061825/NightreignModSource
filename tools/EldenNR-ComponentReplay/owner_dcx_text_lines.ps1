function Apply-DcxTextLines {
    Need ($request.physicalPath.EndsWith('.dcx',[StringComparison]::OrdinalIgnoreCase)) 'DCX_TEXT_LINES_REQUIRES_DCX_PATH'
    Need (Test-Path -LiteralPath $request.targetFile -PathType Leaf) 'DCX_TEXT_LINES_INPUT_MISSING'
    Need ((HashFile $request.targetFile)-ceq$request.expectedTargetSha256) 'DCX_TEXT_LINES_INPUT_CHANGED'
    Binder-Library
    $info=$null
    $raw=[SoulsFormats.DCX]::Decompress([IO.File]::ReadAllBytes($request.targetFile),[ref]$info)
    Need ($info.Type.ToString().StartsWith('DCX_')) 'DCX_TEXT_LINES_REQUIRES_DCX_CONTAINER'
    $strictUtf8=[Text.UTF8Encoding]::new($false,$true)
    try{$text=$strictUtf8.GetString($raw)}catch{throw 'DCX_TEXT_LINES_UNSUPPORTED_ENCODING'}
    Need (-not$text.Contains([char]0)-and-not$text.Contains([char]0xfeff)) 'DCX_TEXT_LINES_UNSUPPORTED_ENCODING'
    $compressionBefore=Json $info
    $planned=$text;$applied=0;$reused=0
    foreach($task in $request.tasks){
        Need ($task.spec.encoding-ceq'utf-8') 'DCX_TEXT_LINES_UNSUPPORTED_ENCODING'
        $newline=[string]$task.spec.newline
        Need ($newline-ceq"`r`n"-or$newline-ceq"`n") 'DCX_TEXT_LINES_UNSUPPORTED_NEWLINE'
        Need (@($task.spec.lines).Count-gt0) 'DCX_TEXT_LINES_REQUIRES_ADDITIONS'
        # No line-ending conversion: reject a conflicting file convention.
        $withoutNewlines=$planned.Replace($newline,'')
        Need (-not$withoutNewlines.Contains("`r")-and-not$withoutNewlines.Contains("`n")) 'DCX_TEXT_LINES_NEWLINE_CONFLICT'
        $seen=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
        foreach($line in $task.spec.lines){
            Need ($line.operation-ceq'ADD') 'DCX_TEXT_LINES_ONLY_EXACT_ADD_SUPPORTED'
            $value=[string]$line.text
            Need ($value.Length-gt0-and$value-ceq$value.Trim()-and-not$value.Contains("`r")-and-not$value.Contains("`n")-and-not$value.Contains([char]0)-and-not$value.Contains([char]0xfeff)) 'DCX_TEXT_LINES_INVALID_LINE'
            Need ($seen.Add($value)) 'DCX_TEXT_LINES_DUPLICATE_TARGET'
            $entries=@([regex]::Split($planned,"\r\n|\n|\r"))
            $exact=@($entries|Where-Object {[string]::Equals($_,$value,[StringComparison]::Ordinal)})
            $equivalent=@($entries|Where-Object {[string]::Equals($_.Trim(),$value,[StringComparison]::OrdinalIgnoreCase)})
            if($exact.Count-eq1-and$equivalent.Count-eq1){$reused++;continue}
            if($equivalent.Count-gt0){
                Conflict $task $value $false @{exact=$exact.Count;equivalent=$equivalent.Count} $true 'DCX_TEXT_LINES_CHANGED_OR_DUPLICATE_TARGET'
                continue
            }
            if($planned.Length-gt0-and-not$planned.EndsWith($newline,[StringComparison]::Ordinal)){$planned+=$newline}
            $planned+=$value+$newline
            $applied++
        }
    }
    if($problems.Count){$script:applied=0;$script:reused=$reused;return}
    $script:applied=$applied;$script:reused=$reused
    if($applied-gt0-and-not$request.inspectOnly){
        $expected=$strictUtf8.GetBytes($planned)
        # Existing bytes are a strict prefix: append-only owns no other line.
        Need ($raw.Length-eq0-or[Linq.Enumerable]::SequenceEqual[byte]($raw,[byte[]]$expected[0..($raw.Length-1)])) 'DCX_TEXT_LINES_UNOWNED_BYTES_CHANGED'
        $packed=[SoulsFormats.DCX]::Compress($expected,$info)
        $readInfo=$null;$readback=[SoulsFormats.DCX]::Decompress($packed,[ref]$readInfo)
        Need (Equal $expected $readback) 'DCX_TEXT_LINES_READBACK_MISMATCH'
        Need ((Json $readInfo)-ceq$compressionBefore) 'DCX_TEXT_LINES_COMPRESSION_CHANGED'
        [IO.Directory]::CreateDirectory((Split-Path $request.outputFile -Parent))|Out-Null
        [IO.File]::WriteAllBytes($request.outputFile,$packed)
        Need ((HashFile $request.outputFile)-ceq(HashBytes $packed)) 'DCX_TEXT_LINES_SERIALIZED_IDENTITY_MISMATCH'
        $script:wroteOutput=$true
        $script:serializedReadback='DCX_TEXT_BYTES_AND_COMPRESSION_METADATA_VERIFIED'
    }
    $script:resolutions.Add(@{resolution='EXACT_LINE_ADD_UNOWNED_BYTES_PRESERVED';encoding='utf-8';compression=($info.Type.ToString());compressionMetadata=$info;sourcePayloadSha256=(HashBytes $raw);resultPayloadSha256=(HashBytes ($strictUtf8.GetBytes($planned)))})
}
