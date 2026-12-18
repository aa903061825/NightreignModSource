using SoulsFormats;
using System.Security.Cryptography;
using System.Text.Json;
// Package already encoded source pixels/mips. No texture encoder is used.
public static class BuildTpfFromDds
{
 public record Pin(string Path,string Sha256);
 public record Texture(string Name,int Format,Pin Dds,bool? Srgb=null);
 public record Plan(string Schema,Pin TemplateTpf,string Output,List<Texture> Textures,bool SfxSingleton=false,bool ReplaceExisting=false);
 static string Hash(byte[] b)=>Convert.ToHexString(SHA256.HashData(b)).ToLowerInvariant();
 static void Need(bool b,string s){if(!b)throw new InvalidDataException(s);}
 public static int Run(string input,string report){
  var opt=new JsonSerializerOptions{PropertyNameCaseInsensitive=true,WriteIndented=true};var p=JsonSerializer.Deserialize<Plan>(File.ReadAllText(input),opt)!;
  Need(p.Schema=="ShaderAdapter.AddSourceDds.v1"&&!File.Exists(p.Output)&&!File.Exists(report),"Fresh supported plan required");
  var bytes=File.ReadAllBytes(p.TemplateTpf.Path);Need(Hash(bytes)==p.TemplateTpf.Sha256,"Stale TPF");var t=TPF.Read(bytes);Need(t.Platform==TPF.TPFPlatform.PC,"PC TPF required");var original=t.Textures.ToArray();
  Need(!p.ReplaceExisting||!p.SfxSingleton,"Replacement and SFX singleton modes are exclusive");
  Need(p.Textures.Count>0&&p.Textures.Select(x=>x.Name).Distinct().Count()==p.Textures.Count&&(p.ReplaceExisting?p.Textures.All(x=>original.Count(y=>y.Name==x.Name)==1):(p.SfxSingleton||p.Textures.All(x=>original.All(y=>y.Name!=x.Name)))),"Unique explicit texture identities required");
  // Keep a separate immutable preimage for selected replacement readback.
  var preimage=p.ReplaceExisting?TPF.Read(bytes):null;
  // SFX named resources use a wrapper whose only texture has the outer stem.
  // Ordinary AddSourceDds callers retain the existing append behavior.
  if(p.SfxSingleton){
   Need(original.Length==1&&p.Textures.Count==1,"SFX singleton requires one native template and one requested texture");
   string name=p.Textures[0].Name;
   Need(System.Text.RegularExpressions.Regex.IsMatch(name,"^s[0-9]{5,8}_[a-z0-9]+$")&&Path.GetFileNameWithoutExtension(p.Output)==name&&Path.GetExtension(p.Output).Equals(".tpf",StringComparison.OrdinalIgnoreCase),"SFX singleton texture name must match the outer TPF stem");
   t.Textures.Clear();
  }
  int preservedNativeCount=p.SfxSingleton?0:p.ReplaceExisting?original.Length-p.Textures.Count:original.Length;
  foreach(var x in p.Textures){
   var dds=File.ReadAllBytes(x.Dds.Path);Need(Hash(dds)==x.Dds.Sha256&&x.Format is 0 or 5 or 108 or 109 or 110 or 102 or 112 or 105,"Supported pinned DDS required");
   Need(dds.Length>148&&dds.AsSpan(0,4).SequenceEqual("DDS "u8),"DDS header required");var d=new DDS(dds);
   // Native format tags 108/109 (DXT1 sRGB) and 110 (DXT5 sRGB) come
   // from this repository's maintained SoulsFormats Headerizer map notes.
   bool srgb=x.Format is 108 or 109 or 110 or 112 || x.Format==105&&x.Srgb==true;
   Need(x.Srgb is null || x.Srgb==srgb,"Explicit source sRGB policy disagrees with the native TPF format tag");
   var expected=x.Format switch {
    0=>DDS.DXGI_FORMAT.BC1_UNORM,
    5=>DDS.DXGI_FORMAT.BC3_UNORM,
    108 or 109=>DDS.DXGI_FORMAT.BC1_UNORM_SRGB,
    110=>DDS.DXGI_FORMAT.BC3_UNORM_SRGB,
    102=>DDS.DXGI_FORMAT.BC7_UNORM,
    112=>DDS.DXGI_FORMAT.BC7_UNORM_SRGB,
    _=>srgb?DDS.DXGI_FORMAT.R8G8B8A8_UNORM_SRGB:DDS.DXGI_FORMAT.R8G8B8A8_UNORM };
   Need(d.header10!=null&&d.header10.dxgiFormat==expected,"TPF format, DDS compression and color-space disagree");
   int width=BitConverter.ToInt32(dds,16),height=BitConverter.ToInt32(dds,12),mips=Math.Max(1,BitConverter.ToInt32(dds,28));
   Need(width>0&&height>0&&width<=16384&&height<=16384&&mips<=15&&BitConverter.ToInt32(dds,132)==3&&BitConverter.ToInt32(dds,140)==1,"Bounded two-dimensional single-texture DDS required");
   long expectedBytes=148;for(int level=0;level<mips;level++) {int w=Math.Max(1,width>>level),h=Math.Max(1,height>>level);
    expectedBytes+=x.Format==105?(long)w*h*4:(long)Math.Max(1,(w+3)/4)*Math.Max(1,(h+3)/4)*(x.Format is 0 or 108 or 109?8:16);}
   Need(dds.LongLength==expectedBytes,"Complete source DDS mip payload extent differs");
   if(p.ReplaceExisting){
    var target=t.Textures.Single(y=>y.Name==x.Name);
    Need(target.Format==x.Format,"Replacement must retain the native format tag");
    // Retain name/order/type/flags and all TPF header fields.
    target.Bytes=dds;
   }else t.Textures.Add(new TPF.Texture(x.Name,(byte)x.Format,0,dds,t.Platform));
  }
  Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(p.Output))!);t.Write(p.Output);var rb=TPF.Read(p.Output);Need(rb.Textures.Count==t.Textures.Count&&rb.Platform==t.Platform&&rb.Flag2==t.Flag2&&rb.Encoding==t.Encoding,"TPF header readback differs");
  foreach(var pair in t.Textures.Zip(rb.Textures)){var a=pair.First;var b=pair.Second;Need(a.Name==b.Name&&a.Format==b.Format&&a.Type==b.Type&&a.Flags1==b.Flags1&&a.Bytes.SequenceEqual(b.Bytes),"Source DDS or preserved texture readback differs");}
  if(preimage is not null){
   Need(preimage.Textures.Count==rb.Textures.Count,"Replacement changed the texture inventory");
   var selected=p.Textures.Select(x=>x.Name).ToHashSet(StringComparer.Ordinal);
   foreach(var pair in preimage.Textures.Zip(rb.Textures)){
    var a=pair.First;var b=pair.Second;
    Need(a.Name==b.Name&&a.Format==b.Format&&a.Type==b.Type&&a.Flags1==b.Flags1,"Replacement changed native texture metadata/order");
    if(!selected.Contains(a.Name))Need(a.Bytes.SequenceEqual(b.Bytes),"Unselected texture bytes changed");
   }
  }
  Need(Hash(File.ReadAllBytes(p.TemplateTpf.Path))==p.TemplateTpf.Sha256&&p.Textures.All(x=>Hash(File.ReadAllBytes(x.Dds.Path))==x.Dds.Sha256),"Source changed during packaging");
  File.WriteAllText(report,JsonSerializer.Serialize(new{state="SOURCE_DDS_PACKED_PIXEL_BYTES_PRESERVED",output=p.Output,sha256=Hash(File.ReadAllBytes(p.Output)),sfxSingleton=p.SfxSingleton,replaceExisting=p.ReplaceExisting,nativeTexturesExact=preservedNativeCount,templateNativeTextures=original.Length,textureCount=rb.Textures.Count,nativeHeaderExact=true,added=rb.Textures.Skip(p.ReplaceExisting?rb.Textures.Count:preservedNativeCount).Select(x=>new{x.Name,x.Format,x.Type,x.Flags1,ddsSha256=Hash(x.Bytes)}),replaced=rb.Textures.Where(x=>p.ReplaceExisting&&p.Textures.Any(y=>y.Name==x.Name)).Select(x=>new{x.Name,x.Format,x.Type,x.Flags1,ddsSha256=Hash(x.Bytes)}),noReencoding=true,gameplay=false},opt));Console.WriteLine("SOURCE_TEXTURES_PACKED "+p.Textures.Count);return 0;
 }
}
