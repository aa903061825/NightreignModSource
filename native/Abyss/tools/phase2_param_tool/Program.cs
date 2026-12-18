// Read-only, exact-member export for Abyss offline audits. Regulation writes use the official CLI.
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using SoulsFormats;
using SoulsFormats.Cryptography;
static string Hash(byte[] b) => Convert.ToHexString(SHA256.HashData(b)).ToLowerInvariant();
static string Name(BinderFile f) => Path.GetFileName((f.Name ?? "").Replace('\\','/'));
try {
    if (args.Length != 4) throw new ArgumentException("usage: <regulation.bin> <NR-defs> <new-output-directory> <PARAM-name-csv>");
    var input=Path.GetFullPath(args[0]); var output=Path.GetFullPath(args[2]);
    if(Directory.Exists(output) && Directory.EnumerateFileSystemEntries(output).Any()) throw new IOException("Existing raw exports are immutable");
    var bytes=File.ReadAllBytes(input); var binder=RegulationDecryptor.DecryptBndWithKey(input,RegulationDecryptor.RegulationKey.EldenRingNightreign);
    if(!ulong.TryParse(binder.Version,out var version)) throw new InvalidDataException("Unrecognized regulation version");
    var defs=Directory.GetFiles(args[1],"*.xml").Select(p=>PARAMDEF.XmlDeserialize(p,true,false)).ToList();
    var tables=new List<object>(); Directory.CreateDirectory(output);
    foreach(var name in args[3].Split(',',StringSplitOptions.RemoveEmptyEntries)) {
        var file=binder.Files.Single(f=>Name(f).Equals(name+".param",StringComparison.OrdinalIgnoreCase));
        var param=PARAM.Read(file.Bytes);
        if(!param.ApplyRegulationVersionedParamdefCarefully(defs,version) && !param.ApplyParamdefCarefully(defs)) {
            // The maintained inspector's exact type/physical-stride fallback: never guess a smaller layout.
            var exact=defs.Where(d=>d.ParamType==param.ParamType && d.GetRowSize(version)==param.DetectedSize).ToArray();
            if(exact.Length!=1) throw new InvalidDataException($"Schema mismatch: {name}, version={version}, size={param.DetectedSize}, exact={exact.Length}");
            if(exact[0].VersionAware) param.ApplyRegulationVersionedParamdef(exact[0],version); else param.ApplyParamdef(exact[0]);
        }
        File.WriteAllBytes(Path.Combine(output,name+".param"),file.Bytes);
        File.WriteAllText(Path.Combine(output,name+".names.json"),JsonSerializer.Serialize(param.Rows.Select(x=>new {id=x.ID,name=x.Name})),new UTF8Encoding(false));
        tables.Add(new {name,type=param.ParamType,rowSize=param.DetectedSize,rows=param.Rows.Count,sha256=Hash(file.Bytes),bytes=file.Bytes.Length});
    }
    var report=new {status="PASS",regulationPath=input,regulationSha256=Hash(bytes),regulationVersion=version,tables,
       allMembers=binder.Files.Select(f=>new {id=f.ID,name=f.Name,sha256=Hash(f.Bytes),bytes=f.Bytes.Length}),regulationWritten=false,networkUsed=false};
    File.WriteAllText(Path.Combine(output,"manifest.json"),JsonSerializer.Serialize(report,new JsonSerializerOptions {WriteIndented=true}),new UTF8Encoding(false));
    Console.WriteLine(JsonSerializer.Serialize(new {status="PASS",tables=tables.Count,regulationVersion=version,regulationSha256=Hash(bytes),regulationWritten=false}));
    return 0;
} catch(Exception e) {Console.Error.WriteLine(e.ToString());return 1;}
