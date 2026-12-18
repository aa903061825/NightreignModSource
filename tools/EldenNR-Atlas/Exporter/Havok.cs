using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using SoulsFormats;

sealed class Havok {
    static readonly Lazy<HavokTypeRegistry> Registry=new(()=>HavokTypeRegistry.Load(IO.Res("HavokTypeRegistry20180100.xml")));
    readonly HavokBinarySerializer reader=new(Registry.Value);
    static MemoryStream Stream(BinderFile f)=>new(f.Bytes.ToArray(),false);
    public Havok(List<BinderFile> files) {
        var comp=files.FirstOrDefault(f=>f.Name.EndsWith(".compendium"));
        if(comp!=null)reader.LoadCompendium(Stream(comp));
    }
    public object[] Decode(BinderFile file)=>reader.ReadAllObjects(Stream(file)).Cast<object>().ToArray();
    public static hkaSkeleton Skeleton(List<BinderFile> files) {
        var f=files.First(x=>Path.GetFileName(x.Name).Equals("skeleton.hkx",StringComparison.OrdinalIgnoreCase));
        return new Havok(f.Bytes.Span.IndexOf("TCRF"u8)>=0 ? files : []).Decode(f).OfType<hkaSkeleton>().Single();
    }
}
