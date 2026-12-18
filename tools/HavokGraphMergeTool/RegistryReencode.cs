using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Security.Cryptography;
using System.Text.Json;
using static CmsgOffsetWrapper;

// Re-emit one complete, hash-pinned graph under its recipient schema. This
// changes storage/type registration only: every typed field and sharing edge
// must survive, and no object may disappear or appear.
internal static class RegistryReencode
{
    static readonly JsonSerializerOptions Json = new() { WriteIndented=true, PropertyNameCaseInsensitive=true };
    record Policy(string Schema, string ExpectedSourceRegistrySha256, string ExpectedTargetRegistrySha256,
        string ExpectedInputSha256, int ExpectedObjectCount, bool RequireSourceRejectedByTarget);
    static string Hash(string path) => Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path))).ToLowerInvariant();
    static void Need(bool condition, string message) { if (!condition) throw new InvalidDataException(message); }
    public static int Run(string sourceRegistry, string input, string targetRegistry, string policy, string output, string report)
    {
        foreach (var path in new[] {sourceRegistry,input,targetRegistry,policy}) Need(File.Exists(path), "Missing input: " + path);
        var p = JsonSerializer.Deserialize<Policy>(File.ReadAllText(policy),Json) ?? throw new InvalidDataException("Null reencode policy");
        Need(p.Schema=="EldenNR.HavokRegistryReencode.v1", "Unexpected reencode schema");
        Need(Hash(sourceRegistry)==p.ExpectedSourceRegistrySha256 && Hash(targetRegistry)==p.ExpectedTargetRegistrySha256
            && Hash(input)==p.ExpectedInputSha256, "Reencode input/registry identity mismatch");
        Need(p.ExpectedObjectCount>0, "A positive exact object count is required");
        output=Path.GetFullPath(output); report=Path.GetFullPath(report);
        Need(!File.Exists(output) && !File.Exists(output+".pending") && !File.Exists(report), "Reencode outputs must be fresh");
        Need(!new[]{sourceRegistry,input,targetRegistry,policy}.Any(x=>Path.GetFullPath(x).Equals(output,StringComparison.OrdinalIgnoreCase)
            || Path.GetFullPath(x).Equals(report,StringComparison.OrdinalIgnoreCase)), "Reencode output overlaps an input");
        Need(!output.Equals(report,StringComparison.OrdinalIgnoreCase), "Graph and report paths must differ");
        var sourceSerializer=new HavokBinarySerializer(HavokTypeRegistry.Load(sourceRegistry));
        var targetSerializer=new HavokBinarySerializer(HavokTypeRegistry.Load(targetRegistry));
        string? originalTargetRejection=null;
        try { targetSerializer.ReadAllObjects(input).ToList(); }
        catch (InvalidDataException error) { originalTargetRejection=error.Message; }
        Need(!p.RequireSourceRejectedByTarget || originalTargetRejection is not null, "Source is already readable by target registry");
        var original=sourceSerializer.ReadAllObjects(input).ToList();
        Need(original.Count==p.ExpectedObjectCount, "Reencode source object count mismatch");
        Directory.CreateDirectory(Path.GetDirectoryName(output)!);
        string pending=output+".pending";
        try
        {
            targetSerializer.Write((IHavokObject)Root(original),pending);
            var readback=targetSerializer.ReadAllObjects(pending).ToList();
            Need(readback.Count==original.Count, "Reencode changed the object count");
            var expectedTypes=original.GroupBy(x=>x.GetType().FullName!).ToDictionary(g=>g.Key,g=>g.Count());
            var actualTypes=readback.GroupBy(x=>x.GetType().FullName!).ToDictionary(g=>g.Key,g=>g.Count());
            Need(expectedTypes.Count==actualTypes.Count && expectedTypes.All(x=>actualTypes.TryGetValue(x.Key,out int n)&&n==x.Value),
                "Reencode changed the object type inventory");
            Compare(Root(original),Root(readback),"root",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
            Need(Hash(input)==p.ExpectedInputSha256 && Hash(sourceRegistry)==p.ExpectedSourceRegistrySha256
                && Hash(targetRegistry)==p.ExpectedTargetRegistrySha256, "Reencode input changed during verification");
            Directory.CreateDirectory(Path.GetDirectoryName(report)!);
            File.Move(pending,output);
            File.WriteAllText(report,JsonSerializer.Serialize(new {schema=p.Schema,status="PASS",input=Path.GetFullPath(input),
                sourceRegistry=Path.GetFullPath(sourceRegistry),targetRegistry=Path.GetFullPath(targetRegistry),
                inputSha256=p.ExpectedInputSha256,outputSha256=Hash(output),objectCount=readback.Count,
                originalTargetRejection,fullTypedGraphPreserved=true,referenceSharingPreserved=true,
                sourceUnchanged=true,targetRegistryReadback=true,gameplayVerified=false},Json));
            Console.WriteLine("REGISTRY_REENCODE_TYPED_READBACK_PASS|Objects="+readback.Count+"|Report="+report);
            return 0;
        }
        finally { if(File.Exists(pending)) File.Delete(pending); }
    }
}
