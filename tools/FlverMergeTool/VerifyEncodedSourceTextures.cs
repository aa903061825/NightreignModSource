using BCnEncoder.Decoder;
using System.Security.Cryptography;
using System.Text.Json;
using SoulsFormats;

// Decode the actual shipped DDS payload and compare it to pinned source RGBA.
public static class VerifyEncodedSourceTextures {
 public record Pin(string Path,string Sha256);
 public record Texture(string Name,Pin Rgba,int Width,int Height,int Format,bool Srgb);
 public record Plan(string Schema,Pin Tpf,List<Texture> Textures,double MaxMeanAbs,double MaxP99Abs);
 static string Sha(byte[] b)=>Convert.ToHexString(SHA256.HashData(b)).ToLowerInvariant();
 static void Need(bool b,string why){if(!b)throw new InvalidDataException(why);}
 static byte[] Read(Pin p){var b=File.ReadAllBytes(p.Path);Need(Sha(b)==p.Sha256,"Stale pinned texture input");return b;}
 public static int Run(string path,string report){
  var options=new JsonSerializerOptions{PropertyNameCaseInsensitive=true,WriteIndented=true};var p=JsonSerializer.Deserialize<Plan>(File.ReadAllText(path),options)!;
  Need(p.Schema=="EldenNR.VerifyEncodedSourceTextures.v1"&&!File.Exists(report)&&p.Textures.Count>0&&p.Textures.Select(t=>t.Name).Distinct().Count()==p.Textures.Count,"Fresh explicit texture verification required");
  Need(p.MaxMeanAbs>0&&p.MaxMeanAbs<=.03&&p.MaxP99Abs>0&&p.MaxP99Abs<=.15,"Bounded source texture quality gates required");
  var bytes=Read(p.Tpf);var tpf=TPF.Read(bytes);Need(tpf.Platform==TPF.TPFPlatform.PC,"PC TPF required");var records=new List<object>();
  var cache=new Dictionary<(string,string),(double,double,double,string)>();
  foreach(var spec in p.Textures){
   var texture=tpf.Textures.Single(t=>t.Name==spec.Name);var dds=new DDS(texture.Bytes);var rgba=Read(spec.Rgba);
   Need(spec.Format is 102 or 106 or 107 or 112&&(spec.Format==112)==spec.Srgb&&texture.Format==spec.Format,"TPF format/color space mismatch");
   Need(dds.header10!=null&&dds.header10.dxgiFormat==(spec.Srgb?DDS.DXGI_FORMAT.BC7_UNORM_SRGB:DDS.DXGI_FORMAT.BC7_UNORM),"Actual DDS compression/color space mismatch");
   Need(dds.dwWidth==spec.Width&&dds.dwHeight==spec.Height&&rgba.LongLength==(long)spec.Width*spec.Height*4,"Native/source texture dimensions mismatch");
   Need(dds.dwMipMapCount==(int)Math.Floor(Math.Log2(Math.Max(spec.Width,spec.Height)))+1,"Incomplete native mip pyramid");
   var key=(Sha(texture.Bytes),spec.Rgba.Sha256);
   if(!cache.TryGetValue(key,out var quality)){
    using var stream=new MemoryStream(texture.Bytes,false);var decoded=new BcDecoder().Decode2D(stream);Need(decoded.Width==spec.Width&&decoded.Height==spec.Height,"Decoded DDS dimensions mismatch");
    long[] histogram=new long[256];long sum=0;byte[] native=new byte[rgba.Length];int maximum=0;
    for(int y=0;y<spec.Height;y++)for(int x=0;x<spec.Width;x++){
     var c=decoded.Span[y,x];int off=(y*spec.Width+x)*4;native[off]=c.r;native[off+1]=c.g;native[off+2]=c.b;native[off+3]=c.a;
     for(int k=0;k<4;k++){int delta=Math.Abs(native[off+k]-rgba[off+k]);histogram[delta]++;sum+=delta;maximum=Math.Max(maximum,delta);}
    }
    long cumulative=0,threshold=(long)Math.Ceiling(rgba.LongLength*.99);int percentile=0;for(;percentile<255;percentile++){cumulative+=histogram[percentile];if(cumulative>=threshold)break;}
    quality=((double)sum/rgba.LongLength/255.0,percentile/255.0,maximum/255.0,Sha(native));cache.Add(key,quality);
   }
   Need(quality.Item1<=p.MaxMeanAbs&&quality.Item2<=p.MaxP99Abs,"Actual native compressed texture differs excessively from source: "+spec.Name);
   records.Add(new{spec.Name,spec.Rgba,spec.Width,spec.Height,texture.Format,dxgi=dds.header10!.dxgiFormat.ToString(),mips=dds.dwMipMapCount,meanAbs=quality.Item1,p99Abs=quality.Item2,maxAbs=quality.Item3,decodedRgbaSha256=quality.Item4,ddsSha256=key.Item1});
   Console.WriteLine("SOURCE_TEXTURE_DECODE_PASS "+spec.Name);
  }
  Read(p.Tpf);foreach(var t in p.Textures)Read(t.Rgba);Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(report))!);
  File.WriteAllText(report,JsonSerializer.Serialize(new{status="CURRENT_SOURCE_NATIVE_TEXTURE_DECODE_PASS",p.Tpf,qualityGates=new{p.MaxMeanAbs,p.MaxP99Abs},textures=records,boundary="Stored channels, dimensions, compression, mips and color-space tags only; game lighting and shader tint checked separately."},options));return 0;
 }
}
