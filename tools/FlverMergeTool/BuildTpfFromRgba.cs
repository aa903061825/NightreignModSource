using SoulsFormats;
using BCnEncoder.Encoder;
using BCnEncoder.Shared;
using System.Security.Cryptography;
using System.Text.Json;

// Standalone texture preparation, without borrowing a model as an encoding carrier.
public static class BuildTpfFromRgba
{
    public record Pin(string Path,string Sha256);
    public record Texture(string Name,Pin Rgba,int Width,int Height,int Format,bool Srgb);
    public record Existing(string Name,string Sha256,int? Format=null);
    public record SourceTextures(Pin Source,List<Existing> Textures);
    public record Plan(string Schema,Pin TemplateTpf,string Output,List<Texture> Textures,List<Existing> PreserveTextures,List<SourceTextures>? AdditionalSources=null);
    static string Hash(byte[] b)=>Convert.ToHexString(SHA256.HashData(b)).ToLowerInvariant();
    static void Need(bool v,string why){if(!v)throw new InvalidDataException(why);}
    public static int Run(string planPath,string reportPath)
    {
        var opt=new JsonSerializerOptions{PropertyNameCaseInsensitive=true,WriteIndented=true};
        var p=JsonSerializer.Deserialize<Plan>(File.ReadAllText(planPath),opt)??throw new InvalidDataException("Missing plan");
        Need(p.Schema=="EldenNR.BuildTpfFromRgba.v1","Unknown schema");
        Need(!File.Exists(p.Output)&&!Directory.Exists(p.Output)&&!File.Exists(reportPath),"Fresh outputs required");
        var sourceBytes=File.ReadAllBytes(p.TemplateTpf.Path);Need(Hash(sourceBytes)==p.TemplateTpf.Sha256,"Stale template TPF");
        var template=TPF.Read(sourceBytes);Need(template.Platform==TPF.TPFPlatform.PC,"PC template required");
        var sources=p.AdditionalSources??[];
        var names=p.Textures.Select(t=>t.Name).Concat(p.PreserveTextures.Select(t=>t.Name)).Concat(sources.SelectMany(s=>s.Textures.Select(t=>t.Name))).ToArray();
        Need((p.Textures.Count>0||sources.Count>0||p.PreserveTextures.Any(x=>x.Format.HasValue))&&names.Length>0&&names.Distinct(StringComparer.OrdinalIgnoreCase).Count()==names.Length,"Nonempty unique texture names and an explicit encoding/import/format edit required");
        var extra=new List<TPF.Texture>();
        foreach(var s in sources){var bytes=File.ReadAllBytes(s.Source.Path);Need(Hash(bytes)==s.Source.Sha256,"Stale additional TPF");var t=TPF.Read(bytes);Need(t.Platform==template.Platform&&s.Textures.Count>0,"Matching platform and explicit texture selection required");foreach(var item in s.Textures){var x=t.Textures.Single(v=>v.Name==item.Name);Need(Hash(x.Bytes)==item.Sha256,"Stale additional texture");extra.Add(x);}}
        foreach(var t in p.Textures){
            Need(!string.IsNullOrWhiteSpace(t.Name)&&Path.GetFileName(t.Name)==t.Name&&!t.Name.Contains('.'),"Texture leaf identity required");
            Need(t.Width>0&&t.Height>0&&t.Width<=16384&&t.Height<=16384&&t.Format is 102 or 106 or 107 or 112,"Bounded BC7 texture required");
            Need((t.Format==112)==t.Srgb,"TPF BC7 format code and explicit sRGB flag disagree");
            var data=File.ReadAllBytes(t.Rgba.Path);Need(data.LongLength==(long)t.Width*t.Height*4&&Hash(data)==t.Rgba.Sha256,"Stale/dimension-mismatched RGBA");
        }
        foreach(var e in p.PreserveTextures){var t=template.Textures.Where(t=>t.Name==e.Name).ToArray();Need(t.Length==1&&Hash(t[0].Bytes)==e.Sha256,"Missing/stale preserved texture");}
        var result=TPF.Read(sourceBytes);result.Textures.Clear();
        foreach(var e in p.PreserveTextures){var item=template.Textures.Single(t=>t.Name==e.Name);if(e.Format is int fmt){Need(fmt is 102 or 106 or 107 or 112,"Explicit BC7 format tag required");var d=new DDS(item.Bytes);Need(d.header10!=null&&d.header10.dxgiFormat==(fmt==112?DDS.DXGI_FORMAT.BC7_UNORM_SRGB:DDS.DXGI_FORMAT.BC7_UNORM),"Format-only BC7 edit must agree with the existing DDS color-space header");item.Format=(byte)fmt;}result.Textures.Add(item);}
        result.Textures.AddRange(extra);
        var encodingCache=new Dictionary<(string,int,int,bool),byte[]>();
        foreach(var t in p.Textures){
            var data=File.ReadAllBytes(t.Rgba.Path);var encoder=new BcEncoder();
            encoder.OutputOptions.GenerateMipMaps=true;encoder.OutputOptions.Format=CompressionFormat.Bc7;
            encoder.OutputOptions.Quality=CompressionQuality.Balanced;encoder.OutputOptions.FileFormat=OutputFileFormat.Dds;
            var key=(t.Rgba.Sha256,t.Width,t.Height,t.Srgb);
            byte[] bytes;
            if(encodingCache.TryGetValue(key,out var cached))bytes=cached;
            else {
            using var s=new MemoryStream();encoder.EncodeToStream(data,t.Width,t.Height,PixelFormat.Rgba32,s);bytes=s.ToArray();
            var dds=new DDS(bytes);Need(dds.header10!=null&&dds.header10.dxgiFormat==DDS.DXGI_FORMAT.BC7_UNORM,"Unexpected BC7 header");
            if(t.Srgb){dds.header10!.dxgiFormat=DDS.DXGI_FORMAT.BC7_UNORM_SRGB;var changed=dds.Write(bytes[148..]);Need(changed.AsSpan(148).SequenceEqual(bytes.AsSpan(148)),"sRGB header changed pixels");bytes=changed;}
            encodingCache.Add(key,bytes);
            }
            result.Textures.Add(new TPF.Texture(t.Name,(byte)t.Format,0,bytes,template.Platform));
            Console.WriteLine("ENCODED "+t.Name);
        }
        var encoded=result.Write();var readback=TPF.Read(encoded);
        Need(readback.Platform==template.Platform&&readback.Flag2==template.Flag2&&readback.Encoding==template.Encoding&&readback.Textures.Count==names.Length,"TPF header/count readback differs");
        for(int i=0;i<result.Textures.Count;i++){var a=result.Textures[i];var b=readback.Textures[i];Need(a.Name==b.Name&&a.Format==b.Format&&a.Flags1==b.Flags1&&a.Type==b.Type&&a.Bytes.SequenceEqual(b.Bytes),"Texture readback differs");}
        foreach(var t in p.Textures){var item=readback.Textures.Single(x=>x.Name==t.Name);var dds=new DDS(item.Bytes);Need(dds.header10!=null&&dds.header10.dxgiFormat==(t.Srgb?DDS.DXGI_FORMAT.BC7_UNORM_SRGB:DDS.DXGI_FORMAT.BC7_UNORM),"BC7 compression/color-space readback disagrees with TPF format");}
        Need(Hash(File.ReadAllBytes(p.TemplateTpf.Path))==p.TemplateTpf.Sha256&&p.Textures.All(t=>Hash(File.ReadAllBytes(t.Rgba.Path))==t.Rgba.Sha256)&&sources.All(s=>Hash(File.ReadAllBytes(s.Source.Path))==s.Source.Sha256),"Source changed during encoding");
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(p.Output))!);File.WriteAllBytes(p.Output,encoded);
        Need(File.ReadAllBytes(p.Output).SequenceEqual(encoded)&&TPF.Read(p.Output).Textures.Count==names.Length,"Disk readback differs");
        File.WriteAllText(reportPath,JsonSerializer.Serialize(new{status="PASS",source=p.TemplateTpf,output=p.Output,sha256=Hash(encoded),headerPreserved=true,sourceHashesUnchanged=true,textures=readback.Textures.Select(t=>new{t.Name,t.Format,t.Type,t.Flags1,bytes=t.Bytes.Length,sha256=Hash(t.Bytes)}),boundary="Standalone native texture encoding/readback; no geometry, material binding, or gameplay proof."},opt));
        return 0;
    }
}
