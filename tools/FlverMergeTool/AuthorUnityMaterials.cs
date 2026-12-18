using SoulsFormats;
using System.Numerics;
using System.Security.Cryptography;
using System.Text.Json;
// Native shader carrier plus explicit appended source sampler schema.
public static class AuthorUnityMaterials
{
 public record Pin(string Path,string Sha256);
 public record Model(Pin Source,string Output);
 public record Texture(string Name,string Path);
 public record Profile(string MaterialName,string Matbin,string NewMatbin,string Shader,List<Texture> Textures,bool ReplaceUnityTextures = false,bool NativeTextureReuse = false);
 public record Plan(string Schema,Pin Oodle,Pin Materials,string OutputMaterials,List<Model> Models,List<Profile> Profiles);
 static string Hash(byte[] b)=>Convert.ToHexString(SHA256.HashData(b)).ToLowerInvariant();
 static void Need(bool b,string s){if(!b)throw new InvalidDataException(s);}
 static string Leaf(string s)=>Path.GetFileName(s.Replace('\\','/'));
 public static int Run(string plan,string report,Action<string,FLVER2> preserve){
  var opt=new JsonSerializerOptions{PropertyNameCaseInsensitive=true,WriteIndented=true};var p=JsonSerializer.Deserialize<Plan>(File.ReadAllText(plan),opt)!;
  Need(p.Schema=="ShaderAdapter.AuthorNativeMaterial.v1"&&!File.Exists(p.OutputMaterials)&&!File.Exists(report)&&p.Models.All(x=>!File.Exists(x.Output)),"Fresh supported outputs required");
  Need(Hash(File.ReadAllBytes(p.Oodle.Path))==p.Oodle.Sha256,"Stale Oodle runtime");System.Runtime.InteropServices.NativeLibrary.Load(p.Oodle.Path);
  var bytes=File.ReadAllBytes(p.Materials.Path);Need(Hash(bytes)==p.Materials.Sha256,"Stale material library");var bnd=BND4.Read(bytes);var before=bnd.Files.ToArray();int id=bnd.Files.Max(x=>x.ID)+1;var receipts=new List<object>();
  Need(p.Profiles.Count>0&&p.Profiles.Select(x=>x.MaterialName).Distinct().Count()==p.Profiles.Count&&p.Profiles.Select(x=>x.NewMatbin).Distinct().Count()==p.Profiles.Count,"Unique material profiles required");
  foreach(var x in p.Profiles){
   Need(x.NewMatbin.StartsWith("XY",StringComparison.Ordinal)&&x.Shader.StartsWith("XY",StringComparison.Ordinal)&&(x.NativeTextureReuse ? x.Textures.Count==0 : x.Textures.Count is >0 and <=8)&&x.Textures.Select(t=>t.Name).Distinct().Count()==x.Textures.Count,"Explicit private material schema required");
   var file=before.Single(y=>Leaf(y.Name)==x.Matbin+".matbin");Need(before.All(y=>Leaf(y.Name)!=x.NewMatbin+".matbin"),"Private material identity occupied");var mat=MATBIN.Read(file.Bytes);
   Need(x.ReplaceUnityTextures?mat.Samplers.Count>4 && mat.Samplers.Skip(4).All(s=>s.Type.StartsWith("XYUnity_",StringComparison.Ordinal)):mat.Samplers.Count==4,"Inspected native four-texture carrier or explicit prior Unity schema required");string shader=mat.ShaderPath;
   if(x.ReplaceUnityTextures)mat.Samplers.RemoveRange(4,mat.Samplers.Count-4);
   mat.ShaderPath=x.Shader+".spx";var donor=mat.Samplers[0];
   foreach(var t in x.Textures)mat.Samplers.Add(new MATBIN.Sampler{Type=t.Name,Path=t.Path,Key=0,Unk14=donor.Unk14});
   var authored=mat.Write();var read=MATBIN.Read(authored);Need(read.ShaderPath==mat.ShaderPath&&read.Samplers.Count==4+x.Textures.Count,"Material schema readback differs");read.ShaderPath=shader;read.Samplers.Clear();read.Samplers.AddRange(MATBIN.Read(file.Bytes).Samplers);Need(read.Write().SequenceEqual(MATBIN.Read(file.Bytes).Write()),"Original native material inverse differs");
   string full=file.Name[..(file.Name.Length-(x.Matbin+".matbin").Length)]+x.NewMatbin+".matbin";bnd.Files.Add(new BinderFile(file.Flags,id++,full,authored));receipts.Add(new{x.MaterialName,x.NewMatbin,x.Shader,samplers=x.Textures,originalParametersPreserved=true,addedSamplerKeys="zero; unclassified native documentation field, runtime resolution pending"});
  }
  foreach(var md in p.Models){var mb=File.ReadAllBytes(md.Source.Path);Need(Hash(mb)==md.Source.Sha256,"Stale model");var model=FLVER2.Read(mb);foreach(var x in p.Profiles){var mat=model.Materials.Single(y=>y.Name==x.MaterialName);Need(Leaf(mat.MTD)==x.Matbin+".matxml"&&(x.ReplaceUnityTextures?mat.Textures.Count>4 && mat.Textures.Skip(4).All(t=>t.ParamName.StartsWith("XYUnity_",StringComparison.Ordinal)):mat.Textures.Count==4),"Model carrier/schema differs");if(x.ReplaceUnityTextures)mat.Textures.RemoveRange(4,mat.Textures.Count-4);mat.MTD=x.NewMatbin+".matxml";foreach(var tex in x.Textures)mat.Textures.Add(new FLVER2.Texture(tex.Name,tex.Path,Vector2.One,FLVER2.Texture.TilingType.Repeat,FLVER2.Texture.TilingType.Repeat,0,0,0));}
   Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(md.Output))!);model.Write(md.Output);preserve(md.Output,model);var rb=FLVER2.Read(md.Output);var original=FLVER2.Read(mb);
   foreach(var x in p.Profiles){int index=rb.Materials.FindIndex(y=>y.Name==x.MaterialName);var mat=rb.Materials[index];Need(mat.MTD==x.NewMatbin+".matxml"&&mat.Textures.Count==4+x.Textures.Count&&mat.Textures.Skip(4).Zip(x.Textures).All(t=>t.First.ParamName==t.Second.Name&&t.First.Path==t.Second.Path),"Model material binding readback differs");rb.Materials[index]=original.Materials[index];}
   string inv=Path.GetTempFileName(),canon=Path.GetTempFileName();try{rb.Write(inv);preserve(inv,rb);original.Write(canon);preserve(canon,original);Need(File.ReadAllBytes(inv).SequenceEqual(File.ReadAllBytes(canon)),"Model geometry/rig/stream inverse changed");}finally{File.Delete(inv);File.Delete(canon);}
  }
  Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(p.OutputMaterials))!);bnd.Write(p.OutputMaterials);var final=BND4.Read(p.OutputMaterials);Need(final.Files.Count==before.Length+p.Profiles.Count,"Material member count changed");foreach(var old in before){var rb=final.Files.Single(x=>x.Name==old.Name);Need(rb.ID==old.ID&&rb.Bytes.SequenceEqual(old.Bytes),"Existing material member changed");}
  Need(Hash(File.ReadAllBytes(p.Materials.Path))==p.Materials.Sha256&&p.Models.All(x=>Hash(File.ReadAllBytes(x.Source.Path))==x.Source.Sha256),"Sources changed during material authoring");File.WriteAllText(report,JsonSerializer.Serialize(new{state="NATIVE_MATERIAL_BINDINGS_WRITTEN",existingMaterialMembersExact=before.Length,profiles=receipts,models=p.Models.Select(x=>new{x.Output,sha256=Hash(File.ReadAllBytes(x.Output)),geometryAndRigInverseExact=true}),gameplay=false},opt));Console.WriteLine("UNITY_MATERIALS_AUTHORED "+p.Profiles.Count);return 0;
 }
}
