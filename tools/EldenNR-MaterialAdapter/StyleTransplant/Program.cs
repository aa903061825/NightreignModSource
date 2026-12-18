using SoulsFormats;
using System.Numerics;
using System.Security.Cryptography;
using System.Text.Json;
using System.Diagnostics;

// A bounded semantic donor-MATBIN and private-shader transplant. Geometry is never sourced from the donor.
internal static class Program
{
    record Pin(string Path,string Sha256);
    record Part(Pin Source,string Output);
    record Profile(string TargetMaterial,string ExpectedTargetMtd,string OutputMatbin,string SourceMatbin,string DonorMaterial,string Role,
        Dictionary<string,string> Samplers,string VertexColorPolicy);
    record Plan(string Schema,Pin Oodle,Pin Dxc,Pin BaseMaterials,Pin SourceMaterials,Pin BaseShader,Pin SourceShader,Pin SourceTextures,
        Pin DonorModel,List<Part> Parts,List<Profile> Profiles,string OutputDirectory,string Report);
    static readonly JsonSerializerOptions Json=new(){PropertyNameCaseInsensitive=true,WriteIndented=true};
    static string Hash(byte[] b)=>Convert.ToHexString(SHA256.HashData(b)).ToLowerInvariant();
    static string FileHash(string p){using var f=File.OpenRead(p);return Convert.ToHexString(SHA256.HashData(f)).ToLowerInvariant();}
    static void Need(bool yes,string why){if(!yes)throw new InvalidDataException(why);}
    static string Leaf(string p)=>Path.GetFileName(p.Replace('\\','/'));
    static string Stem(string p)=>Path.GetFileNameWithoutExtension(Leaf(p));
    static byte[] Read(Pin p){var b=File.ReadAllBytes(p.Path);Need(Hash(b)==p.Sha256,"Stale source "+p.Path);return b;}
    static byte[] WriteModel(FLVER2 model){var p=Path.GetTempFileName();try{NativeSkinVertexStreams.Write(model,p);return File.ReadAllBytes(p);}finally{File.Delete(p);}}
    static string Layout(FLVER2 model,FLVER2.Mesh mesh,bool omitColor=false)=>string.Join(";",mesh.VertexBuffers
        .SelectMany(v=>model.BufferLayouts[v.LayoutIndex].Select(x=>new{v.BufferIndex,x.Stream,x.Type,x.Semantic,x.Index,x.SpecialModifier}))
        .Where(x=>!omitColor||x.Semantic!=FLVER.LayoutSemantic.VertexColor)
        .Select(x=>$"{x.BufferIndex}/{x.Stream}/{x.Type}/{x.Semantic}/{x.Index}/{x.SpecialModifier}"));
    static string Gx(FLVER2 model,FLVER2.Material m)=>m.GXIndex<0?"none":string.Join(";",model.GXLists[m.GXIndex].Select(x=>$"{x.ID}/{x.Unk04}/{Hash(x.Data)}"));
    static void CheckSourceIndependent(Profile p,MATBIN donor)
    {
        Need(p.Role is "opaque" or "transparent" or "skin" or "face" or "eye" or "hair" or "tail","Unknown role");
        Need(p.Samplers.Count==donor.Samplers.Count && p.Samplers.Keys.ToHashSet(StringComparer.Ordinal).SetEquals(donor.Samplers.Select(x=>x.Type)),"Full exact sampler map required: "+p.TargetMaterial);
        foreach(var s in donor.Samplers.Skip(4))
        {
            string v=p.Samplers[s.Type];Need(!string.IsNullOrWhiteSpace(v),"Empty helper: "+s.Type);
            if(s.Type is "XYUnity_DiffuseMap" or "XYUnity_BaseMap") Need(v==p.Samplers[donor.Samplers[0].Type],"Target diffuse identity required: "+p.TargetMaterial);
            else if(s.Type=="XYUnity_NormalMap") Need(v==p.Samplers[donor.Samplers[2].Type],"Target normal identity required: "+p.TargetMaterial);
            else if(s.Type is "XYUnity_MetalMatcap" or "XYUnity_AddMatcapMap" or "XYUnity_ColorRamp" or "XYUnity_Matcap") Need(v==s.Path,"Source-independent ramp/matcap must remain exact: "+s.Type);
            else if(s.Type is "XYUnity_ILMMap" or "XYUnity_DissolveTex" or "XYUnity_DyeingTex" or "XYUnity_ExpressionMaskMap" or "XYUnity_DenierMap" or "XYUnity_BurstTex") Need(v=="xy10u_default_white.tif","Source-dependent mask requires white neutral: "+s.Type);
            else if(s.Type.StartsWith("XYUnity_HighLightTex",StringComparison.Ordinal)||s.Type=="XYUnity_AddMatcap") Need(v=="xy10u_default_black.tif","Source-dependent highlight requires black neutral: "+s.Type);
            else throw new InvalidDataException("Unclassified helper: "+s.Type);
        }
        Need(p.VertexColorPolicy=="neutral-white" || p.VertexColorPolicy=="donor-exact", "Explicit vertex color policy required");
        if(p.Role=="transparent") Need(p.SourceMatbin.EndsWith("_3",StringComparison.Ordinal),"Transparent role requires inspected Xiaoyu clothtrans template");
    }
    static void AddColor(FLVER2 model,FLVER2.Mesh mesh,FLVER2 donor,FLVER2.Mesh donorMesh,Profile profile)
    {
        Need(Layout(model,mesh)==Layout(donor,donorMesh,true),"Target/native donor layout differs beyond COLOR0: "+profile.TargetMaterial);
        Need(mesh.Vertices.All(v=>v.Colors.Count==0&&v.UVs.Count==2&&v.Tangents.Count==1),"Unexpected target vertex attributes: "+profile.TargetMaterial);
        Need(donorMesh.VertexBuffers.Last().BufferIndex==4 && donor.BufferLayouts[donorMesh.VertexBuffers.Last().LayoutIndex].Single().Semantic==FLVER.LayoutSemantic.VertexColor,
            "Donor COLOR0 stream not in native slot 4: "+profile.DonorMaterial);
        Need(Gx(model,model.Materials[mesh.MaterialIndex])==Gx(donor,donor.Materials[donorMesh.MaterialIndex]),"GX carrier differs: "+profile.TargetMaterial);
        Need(profile.VertexColorPolicy=="neutral-white","Geometry-specific donor colors cannot be transplanted by vertex index");
        int layoutIndex=model.BufferLayouts.Count;
        model.BufferLayouts.Add(new FLVER2.BufferLayout{new FLVER.LayoutMember(FLVER.LayoutType.UByte4Norm,FLVER.LayoutSemantic.VertexColor,0,4)});
        mesh.VertexBuffers.Add(new FLVER2.VertexBuffer(layoutIndex){BufferIndex=4});
        foreach(var v in mesh.Vertices)v.Colors.Add(new FLVER.VertexColor(1f,1f,1f,1f));
    }
    static object ReflectSkinVpo(string family,BND4 sourceShader,Pin dxc)
    {
        var outer=sourceShader.Files.Single(f=>Stem(f.Name)==family);var inner=BND4.Read(outer.Bytes);
        var file=inner.Files.Single(f=>Leaf(f.Name)==family+"_Gbuf_Skin.vpo");var tmp=Path.GetTempFileName();
        try
        {
            File.WriteAllBytes(tmp,file.Bytes);var start=new ProcessStartInfo(dxc.Path){UseShellExecute=false,RedirectStandardOutput=true,RedirectStandardError=true};
            start.ArgumentList.Add("-dumpbin");start.ArgumentList.Add(tmp);using var process=Process.Start(start)??throw new InvalidDataException("DXC launch failed");
            string output=process.StandardOutput.ReadToEnd(),error=process.StandardError.ReadToEnd();process.WaitForExit();Need(process.ExitCode==0,"DXC reflection failed: "+error);
            var lines=output.Split('\n');int first=Array.FindIndex(lines,x=>x.Trim()=="; Input signature:");Need(first>=0,"VPO input signature absent: "+family);
            var block=lines.Skip(first+1).TakeWhile(x=>!x.Trim().Equals("; Output signature:")).ToArray();
            string[] required=["POSITION","NORMAL","TANGENT","BLENDINDICES","BLENDWEIGHT","TEXCOORD","COLOR"];
            var actual=block.Where(x=>x.StartsWith("; ",StringComparison.Ordinal)).Select(x=>x.Trim().Split(' ',StringSplitOptions.RemoveEmptyEntries)).Where(x=>x.Length>1).Select(x=>x[1]).ToHashSet(StringComparer.Ordinal);
            foreach(var name in required)Need(actual.Contains(name),"Compiled Gbuf_Skin VPO input missing "+name+": "+family);
            return new{family,vpo=Leaf(file.Name),sha256=Hash(file.Bytes),semantics=required,dxcSha256=dxc.Sha256};
        }
        finally{File.Delete(tmp);}
    }
    static void ModelInverse(byte[] source,byte[] output,HashSet<string> changed)
    {
        var a=FLVER2.Read(source);var b=FLVER2.Read(output);Need(a.Materials.Count==b.Materials.Count&&a.Meshes.Count==b.Meshes.Count,"Model shape changed");
        for(int i=0;i<a.Materials.Count;i++) b.Materials[i]=a.Materials[i];
        for(int i=0;i<a.Meshes.Count;i++)
        {
            var name=a.Materials[a.Meshes[i].MaterialIndex].Name;if(!changed.Contains(name))continue;
            var orig=a.Meshes[i];var next=b.Meshes[i];Need(next.VertexBuffers.Count==orig.VertexBuffers.Count+1 && next.VertexBuffers.Last().BufferIndex==4,"COLOR0 stream absent");
            next.VertexBuffers=orig.VertexBuffers;
            foreach(var v in next.Vertices){Need(v.Colors.Count==1 && v.Colors[0].R==1 && v.Colors[0].G==1 && v.Colors[0].B==1 && v.Colors[0].A==1,"Neutral color changed");v.Colors.Clear();}
        }
        while(b.BufferLayouts.Count>a.BufferLayouts.Count)b.BufferLayouts.RemoveAt(b.BufferLayouts.Count-1);
        Need(WriteModel(a).SequenceEqual(WriteModel(b)),"Material/COLOR0 inverse changed geometry, weights, skeleton, bounds, streams, or GX");
    }
    static int Main(string[] args)
    {
        Need(args.Length==1,"Usage: StyleTransplant <plan.json>");
        var p=System.Text.Json.JsonSerializer.Deserialize<Plan>(File.ReadAllText(args[0]),Json)??throw new InvalidDataException("Missing plan");
        Need(p.Schema=="EldenNR.MaterialStyleTransplant.v1" && p.Parts.Count>0 && p.Profiles.Count>0,"Unsupported or empty plan");
        Need(!Directory.Exists(p.OutputDirectory)&&!File.Exists(p.Report),"Fresh output and report required");
        Need(p.Profiles.Select(x=>x.TargetMaterial).Distinct(StringComparer.Ordinal).Count()==p.Profiles.Count && p.Profiles.Select(x=>x.OutputMatbin).Distinct(StringComparer.Ordinal).Count()==p.Profiles.Count,"Unique target material/private MATBIN required");
        var pins=new List<Pin>{p.Oodle,p.Dxc,p.BaseMaterials,p.SourceMaterials,p.BaseShader,p.SourceShader,p.SourceTextures,p.DonorModel};pins.AddRange(p.Parts.Select(x=>x.Source));
        foreach(var pin in pins)Need(FileHash(pin.Path)==pin.Sha256,"Stale source pin: "+pin.Path);
        System.Runtime.InteropServices.NativeLibrary.Load(p.Oodle.Path);
        var outroot=Path.GetFullPath(p.OutputDirectory);string Out(string rel)=>Path.Combine(outroot,rel);
        var baseMat=BND4.Read(Read(p.BaseMaterials));var sourceMat=BND4.Read(Read(p.SourceMaterials));var donor=FLVER2.Read(Read(p.DonorModel));var sourceTpf=TPF.Read(Read(p.SourceTextures));var sourceShader=BND4.Read(Read(p.SourceShader));
        var vertexSignatures=sourceMat.Files.Where(f=>p.Profiles.Any(x=>x.SourceMatbin==Stem(f.Name))).Select(f=>Stem(MATBIN.Read(f.Bytes).ShaderPath)).Distinct().Select(f=>ReflectSkinVpo(f,sourceShader,p.Dxc)).ToArray();
        var oldMat=baseMat.Files.Select(f=>new{f.ID,f.Name,f.Flags,hash=Hash(f.Bytes)}).ToArray();int nextId=baseMat.Files.Max(f=>f.ID)+1;
        var authored=new Dictionary<string,(string Matbin,MATBIN Source,Profile Profile)>();
        foreach(var x in p.Profiles)
        {
            Need(!baseMat.Files.Any(f=>Stem(f.Name)==x.OutputMatbin),"Private MATBIN already occupied: "+x.OutputMatbin);
            var raw=sourceMat.Files.Single(f=>Stem(f.Name)==x.SourceMatbin);var original=MATBIN.Read(raw.Bytes);CheckSourceIndependent(x,original);
            Need(original.ShaderPath.StartsWith("XY10Unity1Mat",StringComparison.Ordinal),"Unexpected donor shader");
            var donorMaterial=donor.Materials.Single(m=>m.Name==x.DonorMaterial);
            Need(donorMaterial.Textures.Count==original.Samplers.Count && donorMaterial.Textures.Select(t=>t.ParamName).SequenceEqual(original.Samplers.Select(s=>s.Type)),"Donor model/MATBIN sampler type contract differs");
            var copy=MATBIN.Read(raw.Bytes);foreach(var s in copy.Samplers)s.Path=x.Samplers[s.Type];
            var bytes=copy.Write();var rb=MATBIN.Read(bytes);for(int i=0;i<original.Samplers.Count;i++)rb.Samplers[i].Path=original.Samplers[i].Path;
            Need(rb.Write().SequenceEqual(original.Write()),"MATBIN source inverse differs: "+x.TargetMaterial);
            var exemplar=baseMat.Files.SingleOrDefault(f=>Stem(f.Name)==x.ExpectedTargetMtd)??baseMat.Files.First();var path=exemplar.Name[..^Leaf(exemplar.Name).Length]+x.OutputMatbin+".matbin";
            baseMat.Files.Add(new BinderFile(exemplar.Flags,nextId++,path,bytes));authored.Add(x.TargetMaterial,(x.OutputMatbin,copy,x));
        }
        // Refuse stale target material and carrier preimages before creating any output.
        foreach(var part in p.Parts)
        {
            var bnd=BND4.Read(Read(part.Source));var flver=bnd.Files.Single(f=>Leaf(f.Name).EndsWith(".flver",StringComparison.OrdinalIgnoreCase));var model=FLVER2.Read(flver.Bytes);
            foreach(var material in model.Materials.Where(m=>authored.ContainsKey(m.Name)))
            {
                var item=authored[material.Name];Need(Stem(material.MTD)==item.Profile.ExpectedTargetMtd,"Target MTD preimage differs: "+material.Name);
                Need(material.Textures.Count==4&&material.Textures.Select(t=>t.ParamName).SequenceEqual(item.Source.Samplers.Take(4).Select(s=>s.Type)),"Target native sampler preimage differs: "+material.Name);
                Need(item.Profile.Samplers[item.Source.Samplers[0].Type]==material.Textures[0].Path,"Target own-albedo preimage differs: "+material.Name);
            }
        }
        Directory.CreateDirectory(Path.GetDirectoryName(Out("material/allmaterial.matbinbnd.dcx"))!);baseMat.Write(Out("material/allmaterial.matbinbnd.dcx"));
        var matDisk=BND4.Read(Out("material/allmaterial.matbinbnd.dcx"));Need(matDisk.Files.Count==oldMat.Length+p.Profiles.Count,"Material count changed");
        for(int i=0;i<oldMat.Length;i++)Need(matDisk.Files[i].ID==oldMat[i].ID&&matDisk.Files[i].Name==oldMat[i].Name&&matDisk.Files[i].Flags==oldMat[i].Flags&&Hash(matDisk.Files[i].Bytes)==oldMat[i].hash,"Preexisting MATBIN member changed");
        var partReport=new List<object>();
        foreach(var part in p.Parts)
        {
            var bnd=BND4.Read(Read(part.Source));var old=bnd.Files.Select(f=>new{f.ID,f.Name,f.Flags,hash=Hash(f.Bytes)}).ToArray();
            var f=bnd.Files.Single(f=>Leaf(f.Name).EndsWith(".flver",StringComparison.OrdinalIgnoreCase));var t=bnd.Files.Single(f=>Leaf(f.Name).EndsWith(".tpf",StringComparison.OrdinalIgnoreCase));
            var originalBytes=f.Bytes;var model=FLVER2.Read(originalBytes);var active=model.Materials.Where(m=>authored.ContainsKey(m.Name)).Select(m=>m.Name).ToHashSet(StringComparer.Ordinal);
            Need(active.Count>0,"Part has no selected material: "+part.Source.Path);
            foreach(var mesh in model.Meshes)
            {
                var material=model.Materials[mesh.MaterialIndex];if(!active.Contains(material.Name))continue;
                var x=authored[material.Name].Profile;var dm=donor.Meshes.Single(m=>donor.Materials[m.MaterialIndex].Name==x.DonorMaterial);
                AddColor(model,mesh,donor,dm,x);
            }
            foreach(var material in model.Materials.Where(m=>active.Contains(m.Name)))
            {
                var item=authored[material.Name];var x=item.Profile;Need(Stem(material.MTD)==x.ExpectedTargetMtd,"Target material preimage differs: "+material.Name);
                var donorNative=item.Source.Samplers.Take(4).ToArray();Need(material.Textures.Count==4,"Native four-sampler carrier required: "+material.Name);
                for(int i=0;i<4;i++)Need(material.Textures[i].ParamName==donorNative[i].Type,"Native sampler type differs: "+material.Name);
                Need(x.Samplers[donorNative[0].Type]==material.Textures[0].Path,"Own albedo/alpha path differs: "+material.Name);
                material.MTD=item.Matbin+".matxml";material.Textures.Clear();
                foreach(var s in item.Source.Samplers)material.Textures.Add(new FLVER2.Texture(s.Type,s.Path,Vector2.One,FLVER2.Texture.TilingType.Repeat,FLVER2.Texture.TilingType.Repeat,0,0,0));
            }
            f.Bytes=WriteModel(model);ModelInverse(originalBytes,f.Bytes,active);
            var textures=TPF.Read(t.Bytes);var oldTextures=textures.Textures.Select(x=>new{x.Name,x.Type,x.Format,x.Flags1,hash=Hash(x.Bytes)}).ToArray();
            var required=model.Materials.SelectMany(m=>m.Textures).Where(x=>!string.IsNullOrEmpty(x.Path)).Select(x=>Stem(x.Path)).Distinct(StringComparer.OrdinalIgnoreCase).ToArray();var added=new List<string>();
            foreach(var name in required)
            {
                var existing=textures.Textures.Where(x=>x.Name.Equals(name,StringComparison.OrdinalIgnoreCase)).ToArray();Need(existing.Length<=1,"Ambiguous TPF name: "+name);if(existing.Length==1)continue;
                var source=sourceTpf.Textures.SingleOrDefault(x=>x.Name.Equals(name,StringComparison.OrdinalIgnoreCase));Need(source!=null,"Unresolved texture: "+name);
                textures.Textures.Add(source!);added.Add(name);
            }
            t.Bytes=textures.Write();var checkTpf=TPF.Read(t.Bytes);Need(checkTpf.Textures.Count==oldTextures.Length+added.Count,"TPF count changed");
            for(int i=0;i<oldTextures.Length;i++)Need(checkTpf.Textures[i].Name==oldTextures[i].Name&&checkTpf.Textures[i].Type==oldTextures[i].Type&&checkTpf.Textures[i].Format==oldTextures[i].Format&&checkTpf.Textures[i].Flags1==oldTextures[i].Flags1&&Hash(checkTpf.Textures[i].Bytes)==oldTextures[i].hash,"Preexisting texture changed");
            foreach(var name in required)Need(checkTpf.Textures.Count(x=>x.Name.Equals(name,StringComparison.OrdinalIgnoreCase))==1,"Texture closure differs");
            var dest=Out("parts/"+Path.GetFileName(part.Output));Directory.CreateDirectory(Path.GetDirectoryName(dest)!);bnd.Write(dest);var disk=BND4.Read(dest);
            Need(disk.Files.Count==old.Length,"Part member count changed");for(int i=0;i<old.Length;i++){var e=disk.Files[i];Need(e.ID==old[i].ID&&e.Name==old[i].Name&&e.Flags==old[i].Flags,"Part member identity changed");if(e.ID!=f.ID&&e.ID!=t.ID)Need(Hash(e.Bytes)==old[i].hash,"Non-render binder member changed");}
            Need(disk.Files.Single(x=>x.ID==f.ID).Bytes.SequenceEqual(f.Bytes)&&disk.Files.Single(x=>x.ID==t.ID).Bytes.SequenceEqual(t.Bytes),"Part output readback differs");ModelInverse(originalBytes,disk.Files.Single(x=>x.ID==f.ID).Bytes,active);
            partReport.Add(new{part=Path.GetFileName(part.Output),sourceSha256=part.Source.Sha256,outputSha256=FileHash(dest),flverSourceSha256=Hash(originalBytes),flverOutputSha256=Hash(f.Bytes),changedMaterials=active.Order().ToArray(),addedTextures=added,addedColor0Meshes=model.Meshes.Count(m=>active.Contains(model.Materials[m.MaterialIndex].Name)),materialAndColorInverse=true,unrelatedMembersExact=true});
        }
        var shader=BND4.Read(Read(p.BaseShader));var shaderBefore=shader.Files.Select(f=>new{f.ID,f.Name,f.Flags,hash=Hash(f.Bytes)}).ToArray();var changed=new HashSet<string>(StringComparer.Ordinal);var families=new List<object>();int shaderId=shader.Files.Max(f=>f.ID)+1;
        foreach(var name in authored.Values.Select(x=>Stem(x.Source.ShaderPath)).Distinct())
        {
            var source=sourceShader.Files.Single(f=>Stem(f.Name)==name);var sub=BND4.Read(source.Bytes);Need(sub.Files.Count>0 && sub.Files.Any(f=>Leaf(f.Name)==name+"_Gbuf_Skin.vpo"),"Incomplete shader family: "+name);
            var existing=shader.Files.SingleOrDefault(f=>Stem(f.Name)==name);string operation;
            if(existing==null){shader.Files.Add(new BinderFile(source.Flags,shaderId++,source.Name,source.Bytes));operation="append";changed.Add(source.Name);}
            else if(existing.Bytes.SequenceEqual(source.Bytes))operation="already-exact";
            else {Need(existing.Name==source.Name&&existing.Flags==source.Flags,"Private shader identity conflict");existing.Bytes=source.Bytes;changed.Add(source.Name);operation="replace-private";}
            families.Add(new{family=name,sourceSha256=Hash(source.Bytes),memberCount=sub.Files.Count,operation});
        }
        var shaderOut=Out("shader/shaderbdle.shaderbdlebnd.dcx");Directory.CreateDirectory(Path.GetDirectoryName(shaderOut)!);
        if(changed.Count==0)File.Copy(p.BaseShader.Path,shaderOut);else shader.Write(shaderOut);
        var shaderDisk=BND4.Read(shaderOut);foreach(var old in shaderBefore.Where(x=>!changed.Contains(x.Name))){var member=shaderDisk.Files.Single(f=>f.Name==old.Name);Need(member.ID==old.ID&&member.Flags==old.Flags&&Hash(member.Bytes)==old.hash,"Unrelated shader member changed");}
        foreach(var family in authored.Values.Select(x=>Stem(x.Source.ShaderPath)).Distinct()){var source=sourceShader.Files.Single(f=>Stem(f.Name)==family);Need(shaderDisk.Files.Single(f=>Stem(f.Name)==family).Bytes.SequenceEqual(source.Bytes),"Shader family readback differs");}
        foreach(var pin in pins)Need(FileHash(pin.Path)==pin.Sha256,"Input changed during transplant: "+pin.Path);
        var files=Directory.GetFiles(outroot,"*",SearchOption.AllDirectories).ToDictionary(f=>Path.GetRelativePath(outroot,f).Replace('\\','/'),FileHash);
        var report=new{schema=p.Schema,status="STATIC_PASS_GAMEPLAY_PENDING",sourcePins=pins,outputs=files,parts=partReport,materials=p.Profiles.Select(x=>new{x.TargetMaterial,x.OutputMatbin,x.SourceMatbin,x.DonorMaterial,x.Role,x.VertexColorPolicy,x.Samplers}),shaderFamilies=families,vertexSignatures,checks=new{allSourcePinsExact=true,matbinParameterInverse=true,privateShaderMemberMerge=true,modelMaterialAndColorInverse=true,textureClosure=true,unrelatedBinderMembersExact=true,compiledGbufSkinInputReflected=true,donorAndTargetNativeLayoutMatchExceptColor=true,donorAndTargetGxExact=true},limitations=new[]{"Native vertex COLOR0 uses explicitly requested neutral white; donor vertex colors vary and are not transferred by vertex index.","Runtime transparency and final appearance require in-game visual acceptance; no game test performed."}};
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(p.Report))!);File.WriteAllText(p.Report,JsonSerializer.Serialize(report,Json));Console.WriteLine("MATERIAL_STYLE_TRANSPLANT_PASS "+files.Count);return 0;
    }
}
