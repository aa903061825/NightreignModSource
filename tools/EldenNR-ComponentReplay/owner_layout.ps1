function Xml-Key([string]$text){
    if([string]::IsNullOrWhiteSpace($text)){return $null}
    $element=([xml]$text).DocumentElement
    $attrs=@($element.Attributes|Sort-Object Name|ForEach-Object { "$($_.Name)=$($_.Value)" })
    return "$($element.Name)|$($attrs-join'|')|$($element.InnerText)"
}
function Apply-LayoutNodes {

            foreach($op in $spec.nodes){
                $nodes=@($object.SelectNodes('//SubTexture')|Where-Object { $_.GetAttribute('name')-ceq $op.name })
                Need ($nodes.Count-le 1) "Duplicate layout node $($op.name)"
                $old=if($nodes.Count){$nodes[0]}else{$null};$text=if($null-ne $old){$old.OuterXml}else{$null}
                if((Xml-Key $text)-ceq(Xml-Key $op.after)){$script:reused++;continue}
                if((Xml-Key $text)-cne(Xml-Key $op.before)){Conflict $task "$unit/layout/$($op.name)" $op.before $text $op.after;continue}
                $parent=if($null-ne $old){$old.ParentNode}else{$object.DocumentElement}
                if($null-ne $old){[void]$parent.RemoveChild($old)}
                if($null-ne $op.after){$fragment=$object.CreateDocumentFragment();$fragment.InnerXml=$op.after;[void]$parent.AppendChild($fragment)}
                [void]$changed.Add($id);$script:applied++
            }
}
function Write-LayoutMember {
    $stream=[IO.MemoryStream]::new();$settings=[Xml.XmlWriterSettings]::new();$settings.Encoding=$utf8;$settings.Indent=$true;$settings.OmitXmlDeclaration=$true;$writer=[Xml.XmlWriter]::Create($stream,$settings);$object.Save($writer);$writer.Dispose();$entry.member.Bytes=$stream.ToArray();$stream.Dispose()
}
