using SoulsFormats;
using System.Reflection;
using System.Security.Cryptography;
using System.Text.Json;

// Explicit experimental NR split-stream conversion. Unlike Vertex snapshots,
// raw channel comparison also covers the second Position/Normal of ER cloth.
public static class ExactSplitStreamsCommand
{
    record Channel(FLVER.LayoutMember Member, byte[] Bytes);
    static string Hash(byte[] b) => Convert.ToHexString(SHA256.HashData(b));
    static int Field(FLVER2.VertexBuffer b, string n) => (int)typeof(FLVER2.VertexBuffer).GetField(n, BindingFlags.Instance | BindingFlags.NonPublic)!.GetValue(b)!;
    static void Need(bool b, string why) { if (!b) throw new InvalidDataException(why); }
    static List<List<Channel>> Channels(FLVER2 model, byte[] bytes)
    {
        Need(!model.Header.BigEndian, "Little-endian only");
        int data = BitConverter.ToInt32(bytes, 12);
        return model.Meshes.Select(mesh => {
            var result = new List<Channel>();
            foreach (var vb in mesh.VertexBuffers)
            {
                Need(!vb.EdgeCompressed, "Compressed vertex stream unsupported");
                int offset = 0;
                foreach (var member in model.BufferLayouts[vb.LayoutIndex])
                {
                    Need(member.SpecialModifier == 0, "Special layout modifier unsupported");
                    var channel = new byte[member.Size * mesh.Vertices.Count];
                    for (int v = 0; v < mesh.Vertices.Count; v++)
                        Buffer.BlockCopy(bytes, data + Field(vb, "BufferOffset") + v * Field(vb, "VertexSize") + offset, channel, v * member.Size, member.Size);
                    result.Add(new Channel(member, channel)); offset += member.Size;
                }
            }
            return result;
        }).ToList();
    }
    static void Restore(FLVER2 target, byte[] bytes, List<List<Channel>> channels, bool canonicalSlots)
    {
        int data = BitConverter.ToInt32(bytes, 12);
        for (int mi = 0; mi < target.Meshes.Count; mi++)
        {
            int ci = 0;
            foreach (var vb in target.Meshes[mi].VertexBuffers)
            {
                int offset = 0;
                foreach (var member in target.BufferLayouts[vb.LayoutIndex])
                {
                    var c = channels[mi][ci++];
                    Need(member.Type == c.Member.Type && member.Semantic == c.Member.Semantic && member.Index == c.Member.Index,
                        $"Raw channel identity changed at mesh {mi}, channel {ci}");
                    for (int v = 0; v < target.Meshes[mi].Vertices.Count; v++)
                        Buffer.BlockCopy(c.Bytes, v * member.Size, bytes, data + Field(vb, "BufferOffset") + v * Field(vb, "VertexSize") + offset, member.Size);
                    offset += member.Size;
                }
                if (canonicalSlots)
                {
                    var layout = target.BufferLayouts[vb.LayoutIndex];
                    Need(layout.Count == 1, "Canonical NR slot repair requires split streams");
                    var words = new[] { vb.BufferIndex, vb.LayoutIndex, Field(vb,"VertexSize"), Field(vb,"VertexCount"), 0, 0, Field(vb,"VertexSize") * Field(vb,"VertexCount"), Field(vb,"BufferOffset") };
                    byte[] pattern = words.SelectMany(BitConverter.GetBytes).ToArray();
                    int found = -1;
                    for (int i = 128; i <= data - 32; i += 4)
                        if (bytes.AsSpan(i, 32).SequenceEqual(pattern)) { Need(found == -1, "Ambiguous vertex-buffer record"); found = i; }
                    Need(found >= 0, "Vertex-buffer record absent");
                    BitConverter.GetBytes(layout[0].Stream).CopyTo(bytes, found);
                }
            }
            Need(ci == channels[mi].Count, "Raw source channels omitted");
        }
    }
    static object Stable(FLVER2 m) => new {
        m.Nodes, m.Skeletons, m.Dummies,
        Meshes=m.Meshes.Select(x => new {x.NodeIndex,x.Dynamic,x.MaterialIndex,x.BoneIndices,x.FaceSets,x.BoundingBox}).ToArray()
    };
    static string Snapshot(FLVER2 m) => JsonSerializer.Serialize(Stable(m), new JsonSerializerOptions { IncludeFields=true });
    public static int Run(string configPath)
    {
        using var jd=JsonDocument.Parse(File.ReadAllText(configPath));var c=jd.RootElement;
        string source=c.GetProperty("source").GetString()!,output=c.GetProperty("output").GetString()!,report=c.GetProperty("report").GetString()!;
        Need(!File.Exists(output), "Output exists");
        byte[] original=File.ReadAllBytes(source);Need(Hash(original).Equals(c.GetProperty("sourceSha256").GetString(),StringComparison.OrdinalIgnoreCase),"Stale source");
        var s=FLVER2.Read(original);var channels=Channels(s,original);var before=Snapshot(s);
        int[] originalChannelCounts=channels.Select(x=>x.Count).ToArray();
        var addedColors=new List<object>();
        string? colorDonorPath=null,colorDonorHash=null;
        bool restoreOnly=c.TryGetProperty("restoreFrom",out var from);
        FLVER2 target;
        byte[] result;
        if (restoreOnly)
        {
            byte[] intermediate=File.ReadAllBytes(from.GetString()!);
            Need(Hash(intermediate).Equals(c.GetProperty("restoreFromSha256").GetString(),StringComparison.OrdinalIgnoreCase),"Stale spectral input");
            target=FLVER2.Read(intermediate);result=intermediate;
            Need(target.Meshes.Count==s.Meshes.Count && target.Nodes.Count==s.Nodes.Count,"Restore structure mismatch");
            // Material adaptation may remap indices. All other mesh/rig ownership stays exact.
            for(int i=0;i<s.Meshes.Count;i++)s.Meshes[i].MaterialIndex=target.Meshes[i].MaterialIndex;
            before=Snapshot(s);
        }
        else
        {
            int expectedVersion=c.TryGetProperty("expectedInputVersion",out var version)?version.GetInt32():0x2001A;
            Need(expectedVersion is 0x2001A or 0x20021,"Only ER 131098 or NR 131105 input is supported");
            Need(s.Header.Version==expectedVersion,expectedVersion==0x2001A?"Expected ER 131098 source":"Expected NR 131105 source");
            string donor=c.GetProperty("headerDonor").GetString()!;byte[] db=File.ReadAllBytes(donor);
            Need(Hash(db).Equals(c.GetProperty("headerDonorSha256").GetString(),StringComparison.OrdinalIgnoreCase),"Stale header donor");
            var d=FLVER2.Read(db);Need(d.Header.Version==0x20021,"Expected NR header donor");
            var maps=c.GetProperty("meshStreams").EnumerateArray().ToArray();Need(maps.Length==s.Meshes.Count,"Explicit map required for every mesh");
            var whiteColors=new Dictionary<int,int>();
            if(c.TryGetProperty("introducedWhiteVertexColors",out var additions))
            {
                var evidence=c.GetProperty("nativeWhiteColorLayoutDonor");
                colorDonorPath=evidence.GetProperty("path").GetString()!;
                byte[] colorBytes=File.ReadAllBytes(colorDonorPath);colorDonorHash=Hash(colorBytes);
                Need(colorDonorHash.Equals(evidence.GetProperty("sha256").GetString(),StringComparison.OrdinalIgnoreCase),"Stale native color donor");
                var colorModel=FLVER2.Read(colorBytes);Need(colorModel.Header.Version==0x20021,"Expected native color donor");
                int li=evidence.GetProperty("layoutIndex").GetInt32(),mi=evidence.GetProperty("meshIndex").GetInt32();
                Need(li>=0&&li<colorModel.BufferLayouts.Count&&mi>=0&&mi<colorModel.Meshes.Count,"Native color donor selector out of range");
                var cl=colorModel.BufferLayouts[li];
                Need(cl.Count==1&&cl[0].Semantic==FLVER.LayoutSemantic.VertexColor&&cl[0].Type==FLVER.LayoutType.UByte4Norm&&cl[0].Index==0&&cl[0].Stream==7,"Native color donor must declare Color0 at stream7");
                Need(colorModel.Meshes[mi].VertexBuffers.Any(x=>x.LayoutIndex==li),"Native color donor mesh does not consume selected layout");
                var cc=Channels(colorModel,colorBytes)[mi].Single(x=>x.Member.Semantic==FLVER.LayoutSemantic.VertexColor&&x.Member.Index==0);
                Need(cc.Bytes.Length>0&&cc.Bytes.All(x=>x==255),"Native color donor is not uniformly white");
                foreach(var add in additions.EnumerateArray())
                {
                    int mesh=add.GetProperty("meshIndex").GetInt32(),stream=add.GetProperty("stream").GetInt32();
                    Need(mesh>=0&&mesh<s.Meshes.Count&&stream==7&&whiteColors.TryAdd(mesh,stream),"Invalid or duplicate white Color0 introduction");
                    Need(!channels[mesh].Any(x=>x.Member.Semantic==FLVER.LayoutSemantic.VertexColor&&x.Member.Index==0),"Source already has Color0");
                }
                Need(whiteColors.Count>0,"Empty white Color0 introduction");
            }
            s.BufferLayouts.Clear();
            for(int mi=0;mi<s.Meshes.Count;mi++)
            {
                var streams=maps[mi].EnumerateArray().Select(v=>v.GetInt32()).ToArray();
                Need(streams.Length==channels[mi].Count && streams.Distinct().Count()==streams.Length,"One unique stream per original channel required");
                Need(streams.All(x=>x>=0&&x<32),"Native stream slot out of range");
                if(whiteColors.TryGetValue(mi,out int colorStream))
                {
                    Need(!streams.Contains(colorStream),"Introduced Color0 stream is occupied");
                    var member=new FLVER.LayoutMember(FLVER.LayoutType.UByte4Norm,FLVER.LayoutSemantic.VertexColor,0,colorStream);
                    channels[mi].Add(new Channel(member,Enumerable.Repeat((byte)255,s.Meshes[mi].Vertices.Count*4).ToArray()));
                    foreach(var vertex in s.Meshes[mi].Vertices)vertex.Colors.Add(new FLVER.VertexColor(1f,1f,1f,1f));
                    streams=streams.Append(colorStream).ToArray();
                    addedColors.Add(new {mesh=mi,semantic="VertexColor",index=0,stream=colorStream,rgbaBytes=new[]{255,255,255,255}});
                }
                s.Meshes[mi].VertexBuffers.Clear();
                for(int ci=0;ci<channels[mi].Count;ci++)
                {
                    var m=channels[mi][ci].Member;
                    var layout=new FLVER2.BufferLayout {new FLVER.LayoutMember(m.Type,m.Semantic,m.Index,streams[ci],m.SpecialModifier)};
                    s.Meshes[mi].VertexBuffers.Add(new FLVER2.VertexBuffer(s.BufferLayouts.Count));s.BufferLayouts.Add(layout);
                }
            }
            s.Header.Version=d.Header.Version;s.Header.Unk68=d.Header.Unk68;s.Header.SpecialModifier=d.Header.SpecialModifier;s.Header.Unk74=d.Header.Unk74;
            result=s.Write();target=FLVER2.Read(result);
        }
        Restore(target,result,channels,true);
        var readback=FLVER2.Read(result);var after=Channels(readback,result);
        Need(before==Snapshot(readback),"Rig, mesh ownership, bounds or faces changed");
        var records=new List<object>();
        for(int mi=0;mi<channels.Count;mi++)for(int ci=0;ci<channels[mi].Count;ci++)
        {
            Need(channels[mi][ci].Bytes.AsSpan().SequenceEqual(after[mi][ci].Bytes),"Raw geometry channel changed");
            var m=after[mi][ci].Member;
            records.Add(new {mesh=mi,channel=ci,semantic=m.Semantic.ToString(),type=m.Type.ToString(),index=m.Index,stream=m.Stream,sha256=Hash(after[mi][ci].Bytes)});
        }
        Need(Hash(File.ReadAllBytes(source))==Hash(original),"Source changed");
        if(colorDonorPath is not null)Need(Hash(File.ReadAllBytes(colorDonorPath))==colorDonorHash,"Native color donor changed");
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(output))!);File.WriteAllBytes(output,result);
        File.WriteAllText(report,JsonSerializer.Serialize(new {status="EXACT_RAW_CHANNEL_PRESERVATION_PASS_RUNTIME_PENDING",source,sourceSha256=Hash(original),output,outputSha256=Hash(result),meshes=readback.Meshes.Count,nodes=readback.Nodes.Count,rigFacesBoundsPreserved=true,allSourceRawVertexChannelsPreserved=true,originalChannelCounts,introducedWhiteVertexColors=addedColors,nativeWhiteColorLayoutDonor=colorDonorPath,channels=records,scope="Explicit NR split streams; source-specific extra channels retained. Static serialization and raw channel preservation only; renderer compatibility remains pending."},new JsonSerializerOptions{WriteIndented=true}));
        Console.WriteLine($"EXACT_SPLIT_PASS meshes={readback.Meshes.Count} nodes={readback.Nodes.Count}");return 0;
    }
}
