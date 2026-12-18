using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Security.Cryptography;
using System.Text.Json;
using static CmsgOffsetWrapper;

// Rebind an existing character entry to its declared project. It does not edit
// animations, graph states, character properties, controller setup or skeletons.
internal static class CharacterEntryRebind
{
    static readonly JsonSerializerOptions Json = new() { WriteIndented=true, PropertyNameCaseInsensitive=true };
    record Policy(string Schema,string ExpectedRegistrySha256,string ExpectedInputSha256,int ExpectedObjectCount,
        string ProjectFile,string ExpectedProjectSha256,string ExpectedName,string TargetName,
        string ExpectedRigName,string TargetRigName,string ExpectedBehaviorFilename,string TargetBehaviorFilename,
        List<string> ExpectedLuaFiles,List<string> TargetLuaFiles);
    static string Hash(string path)=>Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path))).ToLowerInvariant();
    static void Need(bool ok,string message){if(!ok)throw new InvalidDataException(message);}
    public static int Run(string registryPath,string inputPath,string policyPath,string outputPath,string reportPath)
    {
        registryPath=Path.GetFullPath(registryPath);inputPath=Path.GetFullPath(inputPath);
        outputPath=Path.GetFullPath(outputPath);reportPath=Path.GetFullPath(reportPath);
        var p=JsonSerializer.Deserialize<Policy>(File.ReadAllText(policyPath),Json)??throw new InvalidDataException("Null character-entry policy");
        string project=Path.GetFullPath(p.ProjectFile);
        Need(p.Schema=="EldenNR.CharacterEntryRebind.v1","Unexpected character-entry policy");
        Need(Hash(registryPath)==p.ExpectedRegistrySha256 && Hash(inputPath)==p.ExpectedInputSha256
            && Hash(project)==p.ExpectedProjectSha256,"Character-entry input identity mismatch");
        Need(p.ExpectedObjectCount>0 && System.Text.RegularExpressions.Regex.IsMatch(p.TargetName,@"^c[0-9]{4}$")
            && p.ExpectedName!=p.TargetName,"Explicit distinct character identity required");
        Need(!new[]{registryPath,inputPath,policyPath,project}.Any(x=>Path.GetFullPath(x).Equals(outputPath,StringComparison.OrdinalIgnoreCase)
            || Path.GetFullPath(x).Equals(reportPath,StringComparison.OrdinalIgnoreCase)),"Character-entry output overlaps an input");
        Need(outputPath!=reportPath && !File.Exists(outputPath) && !File.Exists(outputPath+".pending") && !File.Exists(reportPath),"Fresh character-entry output required");
        var serializer=new HavokBinarySerializer(HavokTypeRegistry.Load(registryPath));
        var objects=serializer.ReadAllObjects(inputPath).ToList();
        Need(objects.Count==p.ExpectedObjectCount,"Character-entry object count mismatch");
        var data=objects.OfType<hkbCharacterData>().Single();
        var strings=objects.OfType<hkbCharacterStringData>().Single();
        Need(ReferenceEquals(data.m_stringData,strings),"Character entry has an unexpected string-data owner");
        var projectObjects=serializer.ReadAllObjects(project).ToList();
        var projectStrings=projectObjects.OfType<hkbProjectStringData>().Single();
        Need(projectStrings.m_characterFilenames.Contains(@"Characters\"+p.TargetName+".hkt")
            && projectStrings.m_behaviorFilenames.Contains(p.TargetBehaviorFilename),"Target entry is not declared by the pinned project");
        Need(p.TargetBehaviorFilename==@"Behaviors\"+p.TargetName+".hkt"
            && p.TargetRigName.Replace('/','\\').Contains(@"\"+p.TargetName+@"\")
            && p.TargetLuaFiles.Count==p.ExpectedLuaFiles.Count
            && p.ExpectedLuaFiles.Contains(p.ExpectedName+".hks")
            && p.TargetLuaFiles.SequenceEqual(p.ExpectedLuaFiles.Select(x=>x==p.ExpectedName+".hks"?p.TargetName+".hks":x)),
            "Target character/script closure differs from the explicit identity rebind");
        Need(strings.m_name==p.ExpectedName && strings.m_rigName==p.ExpectedRigName
            && strings.m_behaviorFilename==p.ExpectedBehaviorFilename && strings.m_luaFiles.SequenceEqual(p.ExpectedLuaFiles),
            "Character-entry field preimage mismatch");
        strings.m_name=p.TargetName;strings.m_rigName=p.TargetRigName;
        strings.m_behaviorFilename=p.TargetBehaviorFilename;strings.m_luaFiles=new(p.TargetLuaFiles);
        Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
        string pending=outputPath+".pending";
        try{
            serializer.Write((IHavokObject)Root(objects),pending);
            var actual=serializer.ReadAllObjects(pending).ToList();
            Need(actual.Count==objects.Count,"Character-entry rebind changed object count");
            Compare(Root(objects),Root(actual),"planned",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
            var back=actual.OfType<hkbCharacterStringData>().Single();
            Need(back.m_name==p.TargetName && back.m_behaviorFilename==p.TargetBehaviorFilename
                && back.m_rigName==p.TargetRigName && back.m_luaFiles.SequenceEqual(p.TargetLuaFiles),"Character-entry target readback mismatch");
            // The inverse must reproduce the entire original typed object graph,
            // including sharing. Unrelated donor setup remains unchanged.
            back.m_name=p.ExpectedName;back.m_rigName=p.ExpectedRigName;
            back.m_behaviorFilename=p.ExpectedBehaviorFilename;back.m_luaFiles=new(p.ExpectedLuaFiles);
            var original=serializer.ReadAllObjects(inputPath).ToList();
            Compare(Root(original),Root(actual),"inverse",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
            Need(Hash(registryPath)==p.ExpectedRegistrySha256 && Hash(inputPath)==p.ExpectedInputSha256
                && Hash(project)==p.ExpectedProjectSha256,"Character-entry input changed during verification");
            File.Move(pending,outputPath);
            Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
            File.WriteAllText(reportPath,JsonSerializer.Serialize(new{schema=p.Schema,status="PASS",input=inputPath,
                inputSha256=p.ExpectedInputSha256,output=outputPath,outputSha256=Hash(outputPath),project,
                projectSha256=p.ExpectedProjectSha256,objectCount=objects.Count,
                before=new{name=p.ExpectedName,rig=p.ExpectedRigName,behavior=p.ExpectedBehaviorFilename,luaFiles=p.ExpectedLuaFiles},
                after=new{name=p.TargetName,rig=p.TargetRigName,behavior=p.TargetBehaviorFilename,luaFiles=p.TargetLuaFiles},
                targetProjectDeclarationVerified=true,fullTypedReadback=true,exactInverseVerified=true,
                sourceUnchanged=true,gameplayVerified=false},Json));
            Console.WriteLine("CHARACTER_ENTRY_REBIND_READBACK_PASS|Objects="+objects.Count+"|Report="+reportPath);
            return 0;
        }finally{if(File.Exists(pending))File.Delete(pending);}
    }
}
