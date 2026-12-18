using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Text.RegularExpressions;
using BCnEncoder.Decoder;
using BCnEncoder.Shared;
using SoulsFormats;

sealed class Textures(Files fs) {
    public static readonly string[] Materials=["material/allmaterial.matbinbnd.dcx","material/allmaterial_dlc01.matbinbnd.dcx"];
    Dictionary<string,BinderFile>? library;
    readonly Dictionary<string,byte[]?> jpg=new(StringComparer.OrdinalIgnoreCase);
    readonly Dictionary<string,List<string>> deps=new(StringComparer.OrdinalIgnoreCase);
    static string Key(string path)=>Path.GetFileNameWithoutExtension(path).ToLowerInvariant();
    public string? Albedo(FLVER2.Material m,out System.Numerics.Vector2 tiling,out float opacity) {
        tiling=System.Numerics.Vector2.One;opacity=1;
        if(library==null) {
            library=new(StringComparer.OrdinalIgnoreCase);
            foreach(string lib in Materials.Where(fs.Exists))
                foreach(var f in fs.Bnd(lib))library[Key(f.Name)]=f;
        }
        var slots=m.Textures.Select(t=>(name:t.ParamName,path:t.Path)).ToList();
        if(library.TryGetValue(Key(m.MTD),out var mat)) {
            var bin=MATBIN.Read(mat.Bytes);
            slots.AddRange(bin.Samplers.Select(t=>(t.Type,t.Path)));
            if(bin.ShaderPath.Contains("PhantomWall"))opacity=.06f;
            if(bin.ShaderPath.Contains("SandDecal_ExtraBoss"))opacity=.09f;
            if(bin.ShaderPath.Contains("SandPattern_ExtraBoss"))opacity=.35f;
            if(bin.Params.FirstOrDefault(p=>p.Name=="group_1_CommonUV-UVParam")?.Value is float[] uv && uv.Length>=2)
                tiling=new(uv[0],uv[1]);
            // The dune shader blends four layers. Keep its detailed sand layer in fast mode.
            if(bin.ShaderPath.Contains("SandDune_ExtraBoss")&&bin.Samplers.Any(t=>Key(t.Path)=="aet580_107_a")) {
                if(bin.Params.FirstOrDefault(p=>p.Name=="group_8_CommonUV-UVParam")?.Value is float[] su)
                    tiling=new(su[0],su[1]);
                return "aet580_107_a";
            }
        }
        var choice=slots.FirstOrDefault(t=>!string.IsNullOrWhiteSpace(t.path)&&t.name.Contains("Albedo",StringComparison.OrdinalIgnoreCase));
        string? path=choice.path??slots.FirstOrDefault(t=>!string.IsNullOrEmpty(t.path)&&Key(t.path).EndsWith("_a")).path;
        return path==null?null:Key(path);
    }
    public static IEnumerable<string> Bundles(Files fs, string id) {
        string low=$"chr/{id}_l.texbnd.dcx";
        yield return low;
        if(!fs.Exists(low))yield return $"chr/{id}_h.texbnd.dcx";
    }
    public void Register(IEnumerable<BinderFile> files) {
        foreach(var f in files.Where(f=>f.Name.EndsWith(".tpf",StringComparison.OrdinalIgnoreCase)))
            foreach(var t in TPF.Read(f.Bytes).Textures) {
                string k=Regex.Replace(t.Name,@"_[lh]$","",RegexOptions.IgnoreCase);
                if(k.Contains("_a",StringComparison.OrdinalIgnoreCase)&&!jpg.ContainsKey(k))jpg[k]=ConvertTexture(t);
            }
    }
    public byte[]? Resolve(string key,HashSet<string> inputs) {
        if(deps.TryGetValue(key,out var paths))inputs.UnionWith(paths);
        if(jpg.TryGetValue(key,out var data))return data;
        var m=Regex.Match(key,@"^(aet\d+)_(\d+)");
        if(!m.Success)return null;
        paths=deps[key]=[];
        foreach(string suffix in new[]{"_l",""}) {
            string p=$"asset/aet/{m.Groups[1]}/{m.Value}{suffix}.tpf.dcx";
            paths.Add(p);inputs.Add(p);
            if(!fs.Exists(p))continue;
            var t=TPF.Read(fs.Read(p)).Textures.FirstOrDefault(t=>t.Name.Equals(key+suffix,StringComparison.OrdinalIgnoreCase)||t.Name.Equals(key,StringComparison.OrdinalIgnoreCase));
            if(t!=null)return jpg[key]=ConvertTexture(t);
        }
        return jpg[key]=null;
    }
    // Use a native DDS mip so decoding does not expand a 4K texture to a full RGBA bitmap.
    static byte[]? ConvertTexture(TPF.Texture t) {
        var d=t.Bytes;
        int Int(int offset)=>BitConverter.ToInt32(d,offset);
        if(d.Length<128||Int(0)!=0x20534444)return null;
        int h=Int(12),w=Int(16),levels=Int(28),four=Int(84);
        bool dx=four==0x30315844;
        int code=dx?Int(128):four;
        CompressionFormat? fmt=code switch {
            71 or 72 or 0x31545844=>CompressionFormat.Bc1,
            74 or 75 or 0x33545844=>CompressionFormat.Bc2,
            77 or 78 or 0x35545844=>CompressionFormat.Bc3,
            98 or 99=>CompressionFormat.Bc7,_=>null};
        if(fmt==null)return null;
        int start=dx?148:128,block=fmt==CompressionFormat.Bc1?8:16;
        int Bytes()=>((w+3)/4)*((h+3)/4)*block;
        while(levels-->1 && Math.Max(w,h)>512) {
            start+=Bytes();w=Math.Max(w/2,1);h=Math.Max(h/2,1);
        }
        // In these BC1 cutouts the fourth palette entry is transparent. Decoding
        // them as opaque produces black triangles across the coat and foliage cards.
        bool cutout=Key(t.Name).ToLowerInvariant() is "c7500_fur_a_l" or "c7500_fur_a_h" or "aet005_080_a_l" or "aet005_087_a_l" or "aet005_080_a" or "aet005_087_a";
        if(cutout&&fmt==CompressionFormat.Bc1)fmt=CompressionFormat.Bc1WithAlpha;
        var decoder=new BcDecoder();decoder.Options.IsParallel=false;
        var pixels=decoder.DecodeRaw(d[start..(start+Bytes())],w,h,fmt.Value);
        var bytes=MemoryMarshal.AsBytes(pixels.AsSpan());
        for(int i=0;i<bytes.Length;i+=4)(bytes[i],bytes[i+2])=(bytes[i+2],bytes[i]);
        var pixelFormat=cutout?PixelFormat.Format32bppArgb:PixelFormat.Format32bppRgb;
        using var img=new Bitmap(w,h,pixelFormat);
        var rect=img.LockBits(new Rectangle(0,0,w,h),ImageLockMode.WriteOnly,pixelFormat);
        Marshal.Copy(bytes.ToArray(),0,rect.Scan0,bytes.Length);
        img.UnlockBits(rect);
        using var stream=new MemoryStream();
        img.Save(stream,cutout?ImageFormat.Png:ImageFormat.Jpeg);
        return stream.ToArray();
    }
}
