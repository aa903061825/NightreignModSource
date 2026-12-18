using SoulsFormats;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;

// Pinned material variants for newly exposed source surfaces. The accepted
// shader, parameter schema, render states and all original members stay exact.
public static class AuthorMaterialSamplerVariants {
 public record Pin(string Path,string Sha256);
 public record Variant(string SourceMatbin,string NewMatbin,Dictionary<string,string> Samplers);
 public record Plan(string Schema,string Oodle,Pin Materials,List<Variant> Variants,string Output);
 static string Sha(byte[] b)=>Convert.ToHexString(SHA256.HashData(b)).ToLowerInvariant();
 static string Stem(string s)=>Path.GetFileNameWithoutExtension(s.Replace('\\','/'));
 static void Need(bool ok,string why){if(!ok)throw new InvalidDataException(why);}
 public static int Run(string path,string report){
  var opt=new JsonSerializerOptions{PropertyNameCaseInsensitive=true,WriteIndented=true};var p=JsonSerializer.Deserialize<Plan>(File.ReadAllText(path),opt)!;
  Need(p.Schema=="EldenNR.MaterialSamplerVariants.v1"&&p.Variants.Count>0&&!File.Exists(p.Output)&&!File.Exists(report),"Fresh explicit material variants required");System.Runtime.InteropServices.NativeLibrary.Load(p.Oodle);
  var raw=File.ReadAllBytes(p.Materials.Path);Need(Sha(raw)==p.Materials.Sha256,"Stale material library");var b=BND4.Read(raw);var before=b.Files.Select(f=>(f.ID,f.Name,f.Flags,Bytes:f.Bytes.ToArray())).ToArray();int id=b.Files.Max(f=>f.ID)+1;var rows=new List<object>();
  foreach(var v in p.Variants){
   Need(Regex.IsMatch(v.NewMatbin,"^[A-Za-z0-9_-]+$")&&!b.Files.Any(f=>Stem(f.Name)==v.NewMatbin),"Unique private variant required");var source=b.Files.Single(f=>Stem(f.Name)==v.SourceMatbin);var m=MATBIN.Read(source.Bytes);var canonical=m.Write();var original=m.Samplers.ToDictionary(s=>s.Type,s=>s.Path);string oldSource=m.SourcePath;
   Need(v.Samplers.Count>0&&v.Samplers.Keys.All(k=>original.ContainsKey(k)),"Exact declared sampler names required");
   foreach(var edit in v.Samplers){Need(!string.IsNullOrWhiteSpace(edit.Value)&&!edit.Value.Contains('\0'),"Explicit nonempty texture reference required");m.Samplers.Single(s=>s.Type==edit.Key).Path=edit.Value;}
   m.SourcePath=v.NewMatbin+".matxml";var data=m.Write();var check=MATBIN.Read(data);Need(check.Write().SequenceEqual(data),"Material readback differs");check.SourcePath=oldSource;foreach(var edit in v.Samplers)check.Samplers.Single(s=>s.Type==edit.Key).Path=original[edit.Key];Need(check.Write().SequenceEqual(canonical),"Unrequested shader, parameter or state changed");
   string name=source.Name[..(Math.Max(source.Name.LastIndexOf('\\'),source.Name.LastIndexOf('/'))+1)]+v.NewMatbin+".matbin";b.Files.Add(new BinderFile(source.Flags,id++,name,data));rows.Add(new{v.SourceMatbin,v.NewMatbin,sourceSha256=Sha(source.Bytes),sha256=Sha(data),m.ShaderPath,v.Samplers,protectedFieldsInverseExact=true});
  }
  var bytes=b.Write();var rb=BND4.Read(bytes);Need(rb.Files.Count==b.Files.Count,"Material count differs");for(int i=0;i<rb.Files.Count;i++){var x=rb.Files[i];var e=b.Files[i];Need(x.ID==e.ID&&x.Name==e.Name&&x.Flags==e.Flags&&x.Bytes.SequenceEqual(e.Bytes),"Full library readback differs");if(i<before.Length)Need(x.ID==before[i].ID&&x.Name==before[i].Name&&x.Flags==before[i].Flags&&x.Bytes.SequenceEqual(before[i].Bytes),"Original material changed");}
  Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(p.Output))!);File.WriteAllBytes(p.Output,bytes);Need(File.ReadAllBytes(p.Output).SequenceEqual(bytes)&&Sha(File.ReadAllBytes(p.Materials.Path))==p.Materials.Sha256,"Disk/source identity differs");File.WriteAllText(report,JsonSerializer.Serialize(new{status="MATERIAL_SAMPLER_VARIANTS_READBACK_PASS",input=p.Materials,output=p.Output,sha256=Sha(bytes),variants=rows,originalMembersByteExact=true},opt));Console.WriteLine("MATERIAL_SAMPLER_VARIANTS_READBACK_PASS "+rows.Count);return 0;
 }
}
