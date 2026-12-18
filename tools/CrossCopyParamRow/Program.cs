using SoulsFormats;using SoulsFormats.Cryptography;using System.Text.Json;using System.Security.Cryptography;
static string Short(BinderFile f)=>Path.GetFileName((f.Name??"").Replace('\\',Path.DirectorySeparatorChar).Replace('/',Path.DirectorySeparatorChar));
static List<PARAMDEF> Defs(string d)=>Directory.GetFiles(d,"*.xml",SearchOption.AllDirectories).Select(x=>PARAMDEF.XmlDeserialize(x,true,false)).ToList();
static void Apply(PARAM p,List<PARAMDEF>d){if(p.ApplyRegulationVersionedParamdefCarefully(d,ulong.MaxValue))return;if(p.ApplyParamdefCarefully(d))return;foreach(var def in d){if(p.ParamType==def.ParamType&&(p.DetectedSize==-1||p.DetectedSize==def.GetRowSize(ulong.MaxValue))){if(def.VersionAware)p.ApplyRegulationVersionedParamdef(def,ulong.MaxValue);else p.ApplyParamdef(def);return;}}if(p.ApplyRegulationVersionedParamdefSomewhatCarefully(d,ulong.MaxValue))return;if(p.ApplyParamdefSomewhatCarefully(d))return;throw new Exception("paramdef "+p.ParamType);}
static BND4 Read(string p)=>RegulationDecryptor.DecryptBndWithKey(p,RegulationDecryptor.RegulationKey.EldenRingNightreign);
static string Hash(string p)=>Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(p))).ToLowerInvariant();
static string Signature(PARAM.Row r)=>JsonSerializer.Serialize(r.Cells.Select(c=>new {field=c.Def.InternalName,type=c.Value.GetType().FullName,value=c.Value is float f?(object)BitConverter.SingleToInt32Bits(f):c.Value is double d?(object)BitConverter.DoubleToInt64Bits(d):c.Value}));
if(args.Length==3&&args[0]=="--batch"){
 using var doc=JsonDocument.Parse(File.ReadAllText(args[1]));var cfg=doc.RootElement;
 var src=Path.GetFullPath(cfg.GetProperty("source").GetString()!);var input=Path.GetFullPath(cfg.GetProperty("input").GetString()!);var output=Path.GetFullPath(cfg.GetProperty("output").GetString()!);
 if(File.Exists(output)||File.Exists(args[2])||output.Equals(src,StringComparison.OrdinalIgnoreCase)||output.Equals(input,StringComparison.OrdinalIgnoreCase))throw new Exception("output must be new and separate");
 if(Hash(src)!=cfg.GetProperty("expectedSourceSha256").GetString()||Hash(input)!=cfg.GetProperty("expectedInputSha256").GetString())throw new Exception("stale input hash");
 var sr=Read(src);var tr=Read(input);var defs=Defs(cfg.GetProperty("defs").GetString()!);
 var original=tr.Files.Select(f=>f.Bytes.ToArray()).ToArray();var changed=new Dictionary<string,(int index,Dictionary<int,string> rows)>();var copies=new List<object>();
 foreach(var group in cfg.GetProperty("copies").EnumerateArray().GroupBy(x=>x.GetProperty("param").GetString()!)){
  var sf=sr.Files.Single(x=>Short(x)==group.Key+".param");var ti=tr.Files.FindIndex(x=>Short(x)==group.Key+".param");if(ti<0)throw new Exception("missing target param");
  var sp=PARAM.Read(sf.Bytes);var tp=PARAM.Read(tr.Files[ti].Bytes);Apply(sp,defs);Apply(tp,defs);
  var expected=tp.Rows.ToDictionary(r=>r.ID,Signature);
  foreach(var x in group){int sid=x.GetProperty("sourceId").GetInt32(),nid=x.GetProperty("newId").GetInt32();var row=sp.Rows.Single(r=>r.ID==sid);
   if(expected.ContainsKey(nid))throw new Exception("occupied target ID "+nid);
   if(!row.Cells.Select(c=>c.Def.InternalName).SequenceEqual(tp.Rows[0].Cells.Select(c=>c.Def.InternalName)))throw new Exception("layout mismatch");
   var clone=new PARAM.Row(row){ID=nid};tp.Rows.Add(clone);expected[nid]=Signature(row);copies.Add(new{param=group.Key,sourceId=sid,newId=nid,cells=row.Cells.Count});
  }
  var sorted=tp.Rows.OrderBy(r=>r.ID).ToArray();tp.Rows.Clear();foreach(var r in sorted)tp.Rows.Add(r);tr.Files[ti].Bytes=tp.Write();changed[group.Key]=(ti,expected);
 }
 RegulationDecryptor.EncryptRegulationWithKey(output,tr,RegulationDecryptor.RegulationKey.EldenRingNightreign);
 var back=Read(output);if(back.Files.Count!=tr.Files.Count)throw new Exception("binder member count changed");
 for(int i=0;i<back.Files.Count;i++){
  if(back.Files[i].ID!=tr.Files[i].ID||back.Files[i].Name!=tr.Files[i].Name)throw new Exception("binder identity changed");
  var found=changed.Values.Where(x=>x.index==i).ToArray();if(found.Length==0){if(!back.Files[i].Bytes.SequenceEqual(original[i]))throw new Exception("unselected member changed");continue;}
  var p=PARAM.Read(back.Files[i].Bytes);Apply(p,defs);var expected=found.Single().rows;
  if(p.Rows.Count!=expected.Count||p.Rows.Any(r=>!expected.TryGetValue(r.ID,out var s)||Signature(r)!=s))throw new Exception("physical row readback differs");
 }
 if(Hash(src)!=cfg.GetProperty("expectedSourceSha256").GetString()||Hash(input)!=cfg.GetProperty("expectedInputSha256").GetString())throw new Exception("input modified");
 File.WriteAllText(args[2],JsonSerializer.Serialize(new{status="PASS",sourceSha256=Hash(src),inputSha256=Hash(input),outputSha256=Hash(output),copies,readback="all target rows and unselected binder bytes verified"},new JsonSerializerOptions{WriteIndented=true}));
 Console.WriteLine($"CrossCopyBatch|copies={copies.Count}|physical-readback=PASS");return 0;
}
{
if(args.Length!=7){Console.Error.WriteLine("sourceReg targetReg outReg param sourceId newId defs");return 2;}var sr=Read(args[0]);var tr=Read(args[1]);var defs=Defs(args[6]);var sf=sr.Files.Single(x=>Short(x).Equals(args[3]+".param",StringComparison.OrdinalIgnoreCase));var tf=tr.Files.Single(x=>Short(x).Equals(args[3]+".param",StringComparison.OrdinalIgnoreCase));var sp=PARAM.Read(sf.Bytes);var tp=PARAM.Read(tf.Bytes);Apply(sp,defs);Apply(tp,defs);int sid=int.Parse(args[4]),nid=int.Parse(args[5]);var srow=sp.Rows.Single(x=>x.ID==sid);if(tp.Rows.Any(x=>x.ID==nid))throw new Exception("target row exists");if(srow.Cells.Count!=tp.Rows[0].Cells.Count)throw new Exception("cell-count mismatch");for(int i=0;i<srow.Cells.Count;i++)if(srow.Cells[i].Def.InternalName!=tp.Rows[0].Cells[i].Def.InternalName)throw new Exception($"layout mismatch {i}");var clone=new PARAM.Row(srow){ID=nid};tp.Rows.Add(clone);var sorted=tp.Rows.OrderBy(x=>x.ID).ToList();tp.Rows.Clear();foreach(var r in sorted)tp.Rows.Add(r);tf.Bytes=tp.Write();RegulationDecryptor.EncryptRegulationWithKey(args[2],tr,RegulationDecryptor.RegulationKey.EldenRingNightreign);Console.WriteLine($"CrossCopy|{args[3]}|{sid}->{nid}|cells={srow.Cells.Count}");return 0;

}
