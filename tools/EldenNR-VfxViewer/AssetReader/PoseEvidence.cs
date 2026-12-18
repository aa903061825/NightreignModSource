using System.Collections;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text.Json;
using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using HKLib.Serialization.hk2018.Binary.Util;
using SoulsFormats;

// Read-only, format-aware extraction. Original bytes and object identities are
// retained beside the finite pose configuration; no game asset is rewritten.
static class PoseEvidence {
 // A self-described behavior packfile carries its exact field sizes, offsets,
 // parent types and version hashes. Use those declarations, never disable hash
 // validation or assume that the generic ER registry has NR custom layouts.
 static HavokTypeRegistry SourceRegistry(string file, string fallback) {
  var bytes=File.ReadAllBytes(file);int start=-1;
  for(int i=4;i<bytes.Length-4;i++)if(bytes[i]==84&&bytes[i+1]==89&&bytes[i+2]==80&&bytes[i+3]==69){start=i-4;break;}
  if(start<0)return HavokTypeRegistry.Load(fallback);
  var serializer=new HavokBinarySerializer(HavokTypeRegistry.Load(fallback));var reader=new HavokBinaryReader(bytes);reader.Position=start;
  object? Call(string name,params object[] a)=>typeof(HavokBinarySerializer).GetMethod(name,BindingFlags.NonPublic|BindingFlags.Instance)!.Invoke(serializer,a);
  reader.EnterSection("TYPE");Call("ReadTPTR",reader);
  var strings=(IReadOnlyList<string>)Call("ReadTSTR",reader)!;
  var builders=(IReadOnlyList<HavokTypeBuilder>)Call("ReadTNA1",reader,strings)!;
  var fields=(IReadOnlyList<string>)Call("ReadFSTR",reader)!;Call("ReadTBDY",reader,builders,fields);
  if(reader.GetSectionId()=="THSH") {reader.EnterSection("THSH");int count=(int)reader.ReadHavokVarUInt();for(int i=0;i<count;i++){int index=(int)reader.ReadHavokVarUInt();builders[index].WithHash(reader.ReadUInt32());}reader.ExitSection();}
  var types=builders.Skip(1).Select(b=>b.Build()).ToArray();
  foreach(var t in types.Where(t=>t.Serializable&&t.Kind==HavokType.TypeKind.Record))if(t.Type==null)throw new InvalidDataException("No exact representation for source type "+t.Identity);
  File.WriteAllText(file+".types.json",JsonSerializer.Serialize(types.Select(t=>new{t.Identity,t.Size,t.Alignment,t.Hash,fields=t.Fields.Select(f=>new{f.Name,f.Offset,type=f.Type.Identity})}),new JsonSerializerOptions{WriteIndented=true}));
  return new HavokTypeRegistry(types);
 }
 public static int Run(string registryPath, string behaviorBinder, string animationBinder, string output) {
  output=Path.GetFullPath(output); if(Directory.Exists(output))throw new IOException("Fresh evidence directory required");
  Directory.CreateDirectory(output);
  var oo=Path.GetFullPath(Path.Combine(AppContext.BaseDirectory,"../../../../../FlverMergeTool/bin/Release/net8.0/oo2core_9_win64.dll"));
  if(File.Exists(oo))System.Runtime.InteropServices.NativeLibrary.Load(oo);
  string Hash(byte[] b)=>Convert.ToHexString(SHA256.HashData(b)).ToLowerInvariant();
  var inventories=new List<object>();
  foreach(var source in new[]{behaviorBinder,animationBinder}) {
   var bytes=File.ReadAllBytes(source);var binder=BND4.Read(bytes);var dir=Path.Combine(output,Path.GetFileName(source));Directory.CreateDirectory(dir);
   foreach(var member in binder.Files) {
    var leaf=member.Name.Replace('\\','/').Split('/').Last();var file=Path.Combine(dir,member.ID+"-"+leaf);
    if(File.Exists(file))throw new InvalidDataException("Ambiguous binder leaf "+leaf);
    File.WriteAllBytes(file,member.Bytes);
    inventories.Add(new{binder=Path.GetFullPath(source),binderSha256=Hash(bytes),id=member.ID,name=member.Name,path=Path.GetRelativePath(output,file),sha256=Hash(member.Bytes),size=member.Bytes.Length});
   }
   if(Hash(File.ReadAllBytes(source))!=Hash(bytes))throw new InvalidDataException("Source binder changed during read");
   var comp=Directory.GetFiles(dir,"*.compendium");
   foreach(var file in Directory.GetFiles(dir,"*.hkx")) {
    if(source==animationBinder&&!Path.GetFileName(file).Contains("Skeleton",StringComparison.OrdinalIgnoreCase))continue;
    var serializer=new HavokBinarySerializer(SourceRegistry(file,registryPath));
    if(comp.Length==1)serializer.LoadCompendium(comp[0]);else if(comp.Length>1)throw new InvalidDataException("Ambiguous compendium");
    var roots=serializer.ReadAllObjects(file).ToList();
    var ids=new Dictionary<IHavokObject,int>(ReferenceEqualityComparer.Instance);var nodes=new List<Dictionary<string,object?>>();
    object? Value(object? v) {
     if(v is null || v is string || v is bool || v.GetType().IsPrimitive)return v;
     if(v.GetType().IsEnum)return v.ToString();
     if(v is IHavokObject h) {
      if(ids.TryGetValue(h,out int known))return new{refId=known};
      int id=nodes.Count;ids[h]=id;var node=new Dictionary<string,object?>{{"id",id},{"type",h.GetType().Name}};nodes.Add(node);
      foreach(var p in h.GetType().GetProperties(BindingFlags.Public|BindingFlags.Instance).Where(p=>p.Name.StartsWith("m_")&&p.GetIndexParameters().Length==0))node[p.Name]=Value(p.GetValue(h));
      foreach(var f in h.GetType().GetFields(BindingFlags.Public|BindingFlags.Instance).Where(f=>f.Name.StartsWith("m_")))node[f.Name]=Value(f.GetValue(h));
      return new{refId=id};
     }
     if(v is IEnumerable array)return array.Cast<object?>().Select(Value).ToArray();
     return v.GetType().GetFields(BindingFlags.Public|BindingFlags.Instance).ToDictionary(f=>f.Name,f=>Value(f.GetValue(v)));
    }
    var refs=roots.Select(Value).ToArray();
    File.WriteAllText(file+".objects.json",JsonSerializer.Serialize(new{schema="EldenNR.HavokObjectEvidence.v1",sourceSha256=Hash(File.ReadAllBytes(file)),roots=refs,nodes},new JsonSerializerOptions{WriteIndented=true}));
    Console.WriteLine("POSE_OBJECTS "+Path.GetFileName(file)+" "+nodes.Count);
   }
  }
  File.WriteAllText(Path.Combine(output,"members.json"),JsonSerializer.Serialize(inventories,new JsonSerializerOptions{WriteIndented=true}));
  return 0;
 }
}
