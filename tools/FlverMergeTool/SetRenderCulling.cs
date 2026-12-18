using System.Buffers.Binary;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Serialization;
using SoulsFormats;

// Edit only independently checked face-set cull bytes. No geometry rewrite.
public static class SetRenderCulling
{
    public sealed record Pin(string Path, string Sha256);
    public sealed record Selection(int MeshIndex, string MaterialName, int ExpectedFaceSetCount,
        bool ExpectedCullBackfaces, bool CullBackfaces);
    public sealed record Plan(string Schema, Pin Model, int ExpectedMeshCount,
        List<Selection> Meshes, string Output);
    static readonly JsonSerializerOptions Options = new()
    { PropertyNameCaseInsensitive = true, WriteIndented = true,
      UnmappedMemberHandling = JsonUnmappedMemberHandling.Disallow };
    static void Need(bool ok, string why) { if (!ok) throw new InvalidDataException(why); }
    static string Hash(byte[] b) => Convert.ToHexString(SHA256.HashData(b)).ToLowerInvariant();
    public static int Run(string planPath, string reportPath)
    {
        var p = JsonSerializer.Deserialize<Plan>(File.ReadAllText(planPath), Options)
            ?? throw new InvalidDataException("Missing culling plan");
        Need(p.Schema == "EldenNR.SetRenderCulling.v1", "Unsupported schema");
        Need(!File.Exists(p.Output) && !File.Exists(reportPath), "Fresh output/report required");
        Need(!Path.GetFullPath(p.Output).Equals(Path.GetFullPath(p.Model.Path), StringComparison.OrdinalIgnoreCase), "Source is read-only");
        byte[] src = File.ReadAllBytes(p.Model.Path);
        Need(Hash(src) == p.Model.Sha256.ToLowerInvariant(), "Stale source pin");
        var model = FLVER2.Read(src);
        Need(model.Header.Version == 0x20021 && !model.Header.BigEndian && src.AsSpan(0,8).SequenceEqual("FLVER\0L\0"u8), "Native NR little-endian FLVER required");
        Need(model.Meshes.Count == p.ExpectedMeshCount && p.Meshes.Count > 0, "Explicit mesh count required");
        void Range(int at, int n) => Need(at >= 0 && n >= 0 && (long)at+n <= src.Length, "Physical range outside file");
        int I32(int at) { Range(at,4); return BinaryPrimitives.ReadInt32LittleEndian(src.AsSpan(at,4)); }
        Need(I32(20)==model.Dummies.Count && I32(24)==model.Materials.Count && I32(28)==model.Nodes.Count && I32(32)==model.Meshes.Count, "Reader/header mismatch");
        int meshTable=checked(128+I32(20)*64+I32(24)*32+I32(28)*128);
        int faceCount=I32(80), faceTable=checked(meshTable+model.Meshes.Count*48);
        Range(faceTable,checked(faceCount*32));
        var choices=p.Meshes.ToDictionary(x=>x.MeshIndex);
        foreach(var x in p.Meshes)
        {
            Need(x.MeshIndex>=0 && x.MeshIndex<model.Meshes.Count, "Invalid mesh selection");
            var m=model.Meshes[x.MeshIndex];
            Need(model.Materials[m.MaterialIndex].Name==x.MaterialName && m.FaceSets.Count==x.ExpectedFaceSetCount, "Named mesh/face-set identity differs");
            Need(m.FaceSets.All(f=>f.CullBackfaces==x.ExpectedCullBackfaces), "Culling precondition differs");
        }
        var decisions=new Dictionary<int,bool>(); var changed=new List<int>();
        byte[] output=(byte[])src.Clone();
        for(int mi=0;mi<model.Meshes.Count;mi++)
        {
            var m=model.Meshes[mi];int mr=meshTable+mi*48;
            Need(I32(mr+4)==m.MaterialIndex && I32(mr+32)==m.FaceSets.Count,"Mesh layout differs");
            int refs=I32(mr+36);Range(refs,m.FaceSets.Count*4);
            for(int fi=0;fi<m.FaceSets.Count;fi++)
            {
                int id=I32(refs+fi*4);Need(id>=0 && id<faceCount,"Invalid face-set reference");
                int at=faceTable+id*32;var f=m.FaceSets[fi];
                Need(src[at+5]<=1 && (src[at+5]!=0)==f.CullBackfaces && unchecked((uint)I32(at))==(uint)f.Flags && I32(at+8)==f.Indices.Count,"Physical face-set and reader disagree");
                bool value=choices.TryGetValue(mi,out var x)?x.CullBackfaces:f.CullBackfaces;
                if(decisions.TryGetValue(at+5,out bool old)) Need(old==value,"Shared face-set has conflicting culling selections");
                decisions[at+5]=value;output[at+5]=(byte)(value?1:0);
                if(output[at+5]!=src[at+5])changed.Add(at+5);
            }
        }
        var rb=FLVER2.Read(output);Need(rb.Meshes.Count==model.Meshes.Count,"Readback count differs");
        for(int mi=0;mi<model.Meshes.Count;mi++)
        {
            bool? expected=choices.TryGetValue(mi,out var x)?x.CullBackfaces:null;
            for(int fi=0;fi<model.Meshes[mi].FaceSets.Count;fi++)
            { var a=model.Meshes[mi].FaceSets[fi];var b=rb.Meshes[mi].FaceSets[fi];
              Need(b.CullBackfaces==(expected??a.CullBackfaces) && b.Flags==a.Flags && b.TriangleStrip==a.TriangleStrip && b.Indices.SequenceEqual(a.Indices),"Culling/indices readback differs"); }
        }
        var restored=(byte[])output.Clone();foreach(int at in changed.Distinct())restored[at]=src[at];
        Need(restored.SequenceEqual(src),"Non-culling bytes changed");
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(p.Output))!);File.WriteAllBytes(p.Output,output);
        Need(File.ReadAllBytes(p.Output).SequenceEqual(output) && Hash(File.ReadAllBytes(p.Model.Path))==p.Model.Sha256.ToLowerInvariant(),"Written output/source identity differs");
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(reportPath))!);
        File.WriteAllText(reportPath,JsonSerializer.Serialize(new { state="EXACT_RENDER_CULLING_WRITTEN",source=p.Model,output=p.Output,sha256=Hash(output),selections=p.Meshes,changedOffsets=changed.Distinct().Order().ToArray(),allOtherBytesExact=true,gameplay=false },Options));
        Console.WriteLine($"EXACT_RENDER_CULLING_WRITTEN {changed.Distinct().Count()} bytes; geometry/rig/textures unchanged");return 0;
    }
}
