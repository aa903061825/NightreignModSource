using System.Numerics;
using System.Security.Cryptography;
using SoulsFormats;
using HKLib.hk2018;
using HKLib.Serialization.hk2018.Binary;
static partial class Check {
 static partial void More(string mode){
  if(mode=="maps")Maps();
  if(mode=="banks")Banks();
 }
 static hknpPhysicsSystemData SystemOf(hkRootLevelContainer root)=>root.m_namedVariants.Select(x=>x.m_variant).OfType<hknpPhysicsSceneData>().Single().m_systemDatas.Single();
 static hkRootLevelContainer Parse(byte[] raw)=>(hkRootLevelContainer)new HavokBinarySerializer().Read(new MemoryStream(raw));
 static byte[] Pack(hkRootLevelContainer root){
  using var m=new MemoryStream();new HavokBinarySerializer().Write(root,m);return m.ToArray();
 }
 static byte[] Edit(string id,byte[] raw,string[][] cuts){
  var root=Parse(raw);var sys=SystemOf(root);var bodies=sys.m_bodyCinfos;
  Need(sys.m_constraintCinfos.Count==0&&bodies.All(b=>b.m_shape is hknpCompressedMeshShape or hknpExternMeshShape),"shape/constraints "+id);
  // Refuse serialization changes outside the operation on original objects.
  Need(Pack(root).AsSpan().SequenceEqual(raw),"source roundtrip "+id);
  if(id.StartsWith("h792")){
   Need(bodies.Count==1&&cuts.All(x=>x[2]=="0"&&x[3]==bodies[0].m_name),"target");
   var drop=cuts.Select(o=>int.Parse(o[4])).ToHashSet();
   var body=bodies[0];
   var sh=(hknpExternMeshShape)body.m_shape;
   var geo=((hknpDefaultExternMeshShapeGeometry)sh.m_geometry).m_geometry;
   Need(geo.m_triangles.Select(t=>t.m_material).Distinct().Count()==1&&drop.Count==cuts.Length&&drop.Min()>=0&&drop.Max()<geo.m_triangles.Count,"faces");
   var all=new List<Vector3[]>();C.ShapeTris(sh,Matrix4x4.Identity,all,id);
   var keep=all.Where((v,i)=>!drop.Contains(i)).ToList();
   string pre=Path.Combine(D,"temp-"+id);
   File.WriteAllBytes(pre+".src",raw);
   Roof.WriteHit(pre+".src",keep,pre+".hkx",body.m_name);
   using(var w=new BinaryWriter(File.Create(pre+".f32")))foreach(var tri in keep)foreach(var v in tri){w.Write(v.X);w.Write(v.Y);w.Write(v.Z);}
   Need(global::Verify.Run(new[]{pre+".hkx",pre+".f32"})==0,"tree "+id);
   byte[] res=File.ReadAllBytes(pre+".hkx");
   var back=Parse(res);var part=SystemOf(back).m_bodyCinfos.Single();
   var updated=(hknpExternMeshShape)part.m_shape;
   var mat=((hknpDefaultExternMeshShapeGeometry)updated.m_geometry).m_geometry;
   Need(mat.m_triangles.All(z=>z.m_material==geo.m_triangles[0].m_material),"material");
   updated.m_geometry=sh.m_geometry;updated.m_boundingVolumeData=sh.m_boundingVolumeData;updated.m_numShapeKeyBits=sh.m_numShapeKeyBits;
   Need(Pack(back).AsSpan().SequenceEqual(raw),"shape metadata "+id);
   return res;
  }
  Need(id.StartsWith("h794")||id.StartsWith("h795"),id);
  var removed=cuts.Select(x=>int.Parse(x[2])).ToHashSet();
  Need(cuts.Length==removed.Count&&removed.Count<bodies.Count&&cuts.All(o=>o[4]=="-1"&&bodies[int.Parse(o[2])].m_name==o[3]),"body "+id);
  var old=bodies.ToArray();
  foreach(int j in removed.OrderDescending())bodies.RemoveAt(j);
  byte[] packed=Pack(root);
  var result=Parse(packed);
  var rb=SystemOf(result).m_bodyCinfos;
  Need(rb.Count==bodies.Count,"body count");
  // Independently compare every field of every retained Havok body, material, shape and shared tree.
  var map=new Dictionary<object,object>(ReferenceEqualityComparer.Instance);
  var reverse=new Dictionary<object,object>(ReferenceEqualityComparer.Instance);
  void Deep(object a,object b){
   if(a==null||b==null){Need(a==b,id+" null");return;}
   var t=a.GetType();Need(t==b.GetType(),id+" type");
   if(t.IsPrimitive||t.IsEnum||a is string){
    if(a is float v)Need(BitConverter.SingleToInt32Bits(v)==BitConverter.SingleToInt32Bits((float)b),id+" float");
    else Need(Equals(a,b),id+" scalar");
    return;
   }
   if(!t.IsValueType){
    if(map.TryGetValue(a,out var prior)){Need(ReferenceEquals(b,prior),id+" split reference "+t);return;}
    Need(reverse.TryAdd(b,a),id+" merged reference "+t);map.Add(a,b);
   }
   if(a is System.Collections.IList l&&b is System.Collections.IList q){
    Need(l.Count==q.Count,id+" count");for(int j=0;j<l.Count;j++)Deep(l[j],q[j]);return;
   }
   foreach(var field in Fields(t))Deep(field.GetValue(a),field.GetValue(b));
  }
  Deep(root,result);
  Need(Pack(result).AsSpan().SequenceEqual(packed),id+" roundtrip");
  // Restore in the original object graph to preserve aliased drag/material objects.
  foreach(int j in removed.Order())bodies.Insert(j,old[j]);
  Need(Pack(root).AsSpan().SequenceEqual(raw),"restored "+id);  return packed;
 }
 static void Banks(){
  var cache=new Dictionary<string,byte[]>();
  using var log=new StreamWriter(Path.Combine(D,"banks.tsv")){AutoFlush=true};
  log.WriteLine("level\ttile\tmembers\tbyteIdentical\tedited\tbodiesRemoved\tfacesRemoved\tstatus");
  foreach(char lev in "hl"){
   var list=File.ReadAllLines(Path.Combine(D,lev+"-cuts.tsv")).Skip(1).Select(l=>l.Split('\t')).ToList();
   foreach(string t in tiles){
    string src=Bank(baseMap,t,lev),dst=Bank(output,t,lev);
    var bank=ReadBank(src);
    var plan=list.Where(o=>o[0]==t).GroupBy(o=>o[1]).ToArray();
    var work=new Dictionary<string,byte[]>();
    foreach(var g in plan){
     string id=g.Key;var bf=bank.Files.Single(f=>f.Name.EndsWith("_"+id[1..]+".hkx.dcx"));
     Need(Map(t).Parts.Collisions.Count(a=>a.ModelName==id)==1,"shared part "+id);
     byte[] raw=DCX.Decompress(bf.Bytes).ToArray();
     string key=id+"."+Convert.ToHexString(SHA256.HashData(raw))+"."+string.Join(":",g.Select(o=>o[2]+"/"+o[4]));
     if(!cache.TryGetValue(key,out byte[] mod)){Console.WriteLine($"edit {t} {lev} {id} {g.Count()}");cache[key]=mod=Edit(id,raw,g.ToArray());}
     work.Add(bf.Name,mod);bf.Bytes=DCX.Compress(mod,DCX.Type.DCX_KRAK).ToArray();
    }
    if(work.Count!=0){
     Directory.CreateDirectory(Path.GetDirectoryName(dst));
     bank.Write(dst,Path.ChangeExtension(dst,".hkxbdt"));
    }
    var back=ReadBank(work.Count==0?src:dst);var before=ReadBank(src);
    Need(before.Files.Count==back.Files.Count&&before.Version==back.Version&&before.Format==back.Format&&before.Extended==back.Extended&&before.Unicode==back.Unicode,"header");
    foreach(var (o,f) in before.Files.Zip(back.Files)){
     Need(o.ID==f.ID&&o.Name==f.Name&&o.Flags==f.Flags,"binder identity");
     if(work.TryGetValue(o.Name,out var expect)){
      var bytes=DCX.Decompress(f.Bytes,out DCX.Type type);
      Need(type==DCX.Type.DCX_KRAK&&bytes.Span.SequenceEqual(expect),o.Name);
     }else Need(f.Bytes.Span.SequenceEqual(o.Bytes.Span),o.Name);
    }
    var line=$"{lev}\t{t}\t{before.Files.Count}\t{before.Files.Count-work.Count}\t{work.Count}\t{plan.Sum(g=>g.Count(o=>o[4]=="-1"))}\t{plan.Sum(g=>g.Sum(o=>int.Parse(o[5])))}\tPASS";
    log.WriteLine(line);Console.WriteLine(line);
   }
  }
 }
}


