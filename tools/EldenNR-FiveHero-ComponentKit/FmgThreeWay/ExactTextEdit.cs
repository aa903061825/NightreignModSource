using System.Security.Cryptography;
using System.Text.Json;
using SoulsFormats;

internal static class ExactTextEdit
{
    public static int Run(string input, string plan, string report, string output)
    {
        input=Path.GetFullPath(input); output=Path.GetFullPath(output);
        if (input.Equals(output,StringComparison.OrdinalIgnoreCase) || File.Exists(output)) throw new IOException("Output must be new and distinct");
        using var doc=JsonDocument.Parse(File.ReadAllText(plan));
        var root=doc.RootElement;
        var hash=Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(input)));
        if (!hash.Equals(root.GetProperty("ExpectedSourceSha256").GetString(),StringComparison.OrdinalIgnoreCase)) throw new InvalidDataException("Stale source hash");
        var bnd=BND4.Read(input);
        var expected=new Dictionary<int,FMG>();
        var seen=new HashSet<(int,int,int)>();
        foreach(var edit in root.GetProperty("Edits").EnumerateArray())
        {
            int member=edit.GetProperty("MemberId").GetInt32(), id=edit.GetProperty("RowId").GetInt32(), occurrence=edit.GetProperty("Occurrence").GetInt32();
            if (!seen.Add((member,id,occurrence))) throw new InvalidDataException("Duplicate edit");
            var file=bnd.Files.Single(f=>f.ID==member);
            if (Path.GetFileName(file.Name.Replace('\\','/'))!=edit.GetProperty("MemberName").GetString()) throw new InvalidDataException("Member mismatch");
            if (!expected.TryGetValue(member,out var fmg)) expected.Add(member,fmg=FMG.Read(file.Bytes));
            var entry=fmg.Entries.Where(e=>e.ID==id).ElementAt(occurrence);
            if (entry.Text!=edit.GetProperty("ExpectedText").GetString()) throw new InvalidDataException("Stale row text");
            entry.Text=edit.GetProperty("Text").GetString();
        }
        foreach(var pair in expected) bnd.Files.Single(f=>f.ID==pair.Key).Bytes=pair.Value.Write();
        Directory.CreateDirectory(Path.GetDirectoryName(output)!);
        string temp=output+"."+Guid.NewGuid().ToString("N")+".tmp";
        try
        {
            bnd.Write(temp);
            var check=BND4.Read(temp);
            if (check.Files.Count!=bnd.Files.Count) throw new InvalidDataException("Member count changed");
            for(int i=0;i<bnd.Files.Count;i++)
            {
                var a=bnd.Files[i];var b=check.Files[i];
                if(a.ID!=b.ID || a.Name!=b.Name || !a.Bytes.SequenceEqual(b.Bytes)) throw new InvalidDataException("Member readback mismatch");
                if(expected.TryGetValue(a.ID,out var wanted))
                {
                    var actual=FMG.Read(b.Bytes);
                    if(!wanted.Entries.Select(e=>(e.ID,e.Text)).SequenceEqual(actual.Entries.Select(e=>(e.ID,e.Text)))) throw new InvalidDataException("FMG readback mismatch");
                }
            }
            File.Move(temp,output);
            File.WriteAllText(report,JsonSerializer.Serialize(new{Status="PASS",Input=input,Output=output,SourceSha256=hash,EditedRows=seen.Count,EditedMembers=expected.Keys,UntouchedMembers=bnd.Files.Count-expected.Count,Readback="All members and all FMG row occurrences exact"},new JsonSerializerOptions{WriteIndented=true}));
            Console.WriteLine($"SetTexts|Rows={seen.Count}|Members={expected.Count}|PASS");
            return 0;
        }
        finally { if(File.Exists(temp)) File.Delete(temp); }
    }
}
