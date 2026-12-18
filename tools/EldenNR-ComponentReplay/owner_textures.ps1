function Apply-Textures {
    Binder-Library
    $target=[SoulsFormats.TPF]::Read($request.targetFile)
    foreach($task in $request.tasks){
        $spec=$task.spec;$textures=@($target.Textures|Where-Object Name -ceq $spec.texture);Need ($textures.Count-eq 1) 'Missing/ambiguous target texture'
        $current=$textures[0]
        $donor=[SoulsFormats.TPF]::Read((Resolve-Reference $task $spec.payload));$after=@($donor.Textures|Where-Object Name -ceq $spec.texture);Need ($after.Count-eq 1) 'Missing donor texture'
        $source=[SoulsFormats.TPF]::Read((Resolve-Reference $task (Value $spec 'sourceBaseTpf' (Value $task.file 'source'))));$before=@($source.Textures|Where-Object Name -ceq $spec.texture);Need ($before.Count-eq 1) 'Missing source texture'
        Need ((HashBytes $after[0].Bytes)-ceq $spec.acceptedTextureHash-and(HashBytes $before[0].Bytes)-ceq $spec.sourceBeforeTextureHash) 'Texture donor identity differs'
        $bytes=$current.Bytes;$new=$after[0].Bytes;$old=$before[0].Bytes
        Need ($bytes.Length-eq $new.Length-and$bytes.Length-eq $old.Length-and[Text.Encoding]::ASCII.GetString($bytes,84,4)-ceq'DX10'-and[BitConverter]::ToInt32($bytes,128)-eq 98) 'Incompatible BC7 atlas format'
        Need (([Convert]::ToHexString($bytes,0,148))-ceq([Convert]::ToHexString($old,0,148))-and([Convert]::ToHexString($bytes,0,148))-ceq([Convert]::ToHexString($new,0,148))) 'Atlas header differs'
        $width=[BitConverter]::ToInt32($bytes,16);$height=[BitConverter]::ToInt32($bytes,12);$mips=[Math]::Max(1,[BitConverter]::ToInt32($bytes,28));$offset=148;$seen=[Collections.Generic.HashSet[int]]::new()
        for($level=0;$level-lt $mips;$level++){
            $mw=[Math]::Max(1,$width-shr$level);$mh=[Math]::Max(1,$height-shr$level);$bw=[int][Math]::Ceiling($mw/4.0);$bh=[int][Math]::Ceiling($mh/4.0);$scale=[Math]::Pow(2,$level)
            foreach($rect in $spec.rectangles){
                Need ($rect.X-ge 0-and$rect.Y-ge 0-and$rect.Width-gt 0-and$rect.Height-gt 0-and($rect.X+$rect.Width)-le $width-and($rect.Y+$rect.Height)-le $height) 'Atlas rectangle out of bounds'
                $x0=[int][Math]::Floor($rect.X/$scale/4);$y0=[int][Math]::Floor($rect.Y/$scale/4);$x1=[Math]::Min($bw,[int][Math]::Ceiling(($rect.X+$rect.Width)/$scale/4));$y1=[Math]::Min($bh,[int][Math]::Ceiling(($rect.Y+$rect.Height)/$scale/4))
                for($y=$y0;$y-lt $y1;$y++){for($x=$x0;$x-lt $x1;$x++){
                    $pos=$offset+16*($y*$bw+$x);if(-not$seen.Add($pos)){continue}
                    $actual=[Convert]::ToHexString($bytes,$pos,16);$desired=[Convert]::ToHexString($new,$pos,16);$expected=[Convert]::ToHexString($old,$pos,16)
                    if($actual-ceq $desired){$script:reused++;continue}
                    if($actual-cne $expected){Conflict $task "$($spec.texture)/mip$level/$x/$y" $expected $actual $desired 'ATLAS_BLOCK_CONFLICT';continue}
                    [Array]::Copy($new,$pos,$bytes,$pos,16);$script:applied++
                }}
            }
            $offset+=16*$bw*$bh
        }
        Need ($offset-eq $bytes.Length) 'Atlas mip extent mismatch'
    }
    if($problems.Count-gt 0-or$request.inspectOnly-or$script:applied-eq 0){return}
    $target.Write($request.outputFile)
    $check=[SoulsFormats.TPF]::Read($request.outputFile)
    Need ($target.Textures.Count-eq $check.Textures.Count) 'Texture count changed'
    for($i=0;$i-lt $target.Textures.Count;$i++){Need ($target.Textures[$i].Name-ceq $check.Textures[$i].Name-and(HashBytes $target.Textures[$i].Bytes)-ceq(HashBytes $check.Textures[$i].Bytes)) 'Texture readback differs'}
    $script:wroteOutput=$true
}
