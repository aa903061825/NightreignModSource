using System.Collections;
using System.Reflection;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Serialization;
using System.Text.RegularExpressions;
using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using static CmsgOffsetWrapper;

// Three private NR behavior entry graphs, with the existing Lua owner retained.
// This does not retarget animation, controller, state or shared behavior semantics.
internal static class CharacterResourceEntriesRelocate
{
    sealed record Input(string Path, string Sha256, int ObjectCount);
    sealed record Policy(string Schema, string SourceCharacter, string TargetCharacter,
        string ExpectedRegistrySha256, Input Project, Input Character, Input Behavior,
        List<string> SharedBehaviorFilenames, string ExpectedProjectSourcePath,
        string ExpectedRigName, List<string> ExpectedLuaFiles);
    sealed record Change(string Role, string Field, string Before, string After);
    static readonly JsonSerializerOptions Json = new() {
        WriteIndented=true, PropertyNameCaseInsensitive=true,
        UnmappedMemberHandling=JsonUnmappedMemberHandling.Disallow
    };
    static string Hash(string path)=>Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path))).ToLowerInvariant();
    static void Need(bool value,string reason){if(!value)throw new InvalidDataException(reason);}
    static string Replace(string value,string before,string after)=>value.Replace(before,after,StringComparison.Ordinal);
    static Dictionary<string,int> Types(List<IHavokObject> objects)=>objects.GroupBy(o=>o.GetType().FullName!).ToDictionary(g=>g.Key,g=>g.Count());
    static void EqualTypes(List<IHavokObject> before,List<IHavokObject> after){
        var a=Types(before);var b=Types(after);
        Need(before.Count==after.Count && a.Count==b.Count && a.All(p=>b.GetValueOrDefault(p.Key)==p.Value),"Entry object/type inventory changed");
    }
    static List<(string Path,string Value)> Strings(object root){
        var values=new List<(string,string)>();var seen=new HashSet<object>(ReferenceEqualityComparer.Instance);
        void Walk(object? value,string path){
            if(value is null)return;
            if(value is string text){values.Add((path,text));return;}
            var type=value.GetType();if(type.IsPrimitive||type.IsEnum||value is decimal)return;
            if(!type.IsValueType&&!seen.Add(value))return;
            if(value is IList list){for(int i=0;i<list.Count;i++)Walk(list[i],path+"["+i+"]");return;}
            foreach(var field in type.GetFields(BindingFlags.Public|BindingFlags.Instance))Walk(field.GetValue(value),path+"."+field.Name);
        }
        Walk(root,"root");return values;
    }
    static List<Change> Apply(string role,List<IHavokObject> objects,Policy p,bool inverse){
        string from=inverse?p.TargetCharacter:p.SourceCharacter,to=inverse?p.SourceCharacter:p.TargetCharacter;
        var changes=new List<Change>();
        void Scalar(string field,string actual,string expected,Action<string> assign){
            Need(actual==expected,role+":"+field+" preimage mismatch");
            string target=Replace(expected,from,to);Need(target!=expected,role+":"+field+" does not contain the declared identity");
            assign(target);changes.Add(new(role,field,actual,target));
        }
        if(role=="project"){
            var data=objects.OfType<hkbProjectData>().Single();
            var strings=objects.OfType<hkbProjectStringData>().Single();
            Need(ReferenceEquals(data.m_stringData,strings),"Unexpected project string-data owner");
            var expectedBehaviors=new[]{@"Behaviors\"+from+".hkt"}.Concat(p.SharedBehaviorFilenames).ToArray();
            Need(strings.m_behaviorFilenames.SequenceEqual(expectedBehaviors,StringComparer.Ordinal)
                &&strings.m_characterFilenames.SequenceEqual(new[]{@"Characters\"+from+".hkt"},StringComparer.Ordinal),"Project declarations differ from the explicit private/shared closure");
            Scalar("hkbProjectStringData.behaviorFilenames[0]",strings.m_behaviorFilenames[0]!,expectedBehaviors[0],s=>strings.m_behaviorFilenames[0]=s);
            Scalar("hkbProjectStringData.characterFilenames[0]",strings.m_characterFilenames[0]!,@"Characters\"+from+".hkt",s=>strings.m_characterFilenames[0]=s);
            string expected=inverse?Replace(p.ExpectedProjectSourcePath,p.SourceCharacter,p.TargetCharacter):p.ExpectedProjectSourcePath;
            Scalar("hkbProjectStringData.fullPathToSource",strings.m_fullPathToSource!,expected,s=>strings.m_fullPathToSource=s);
        }else if(role=="character"){
            var data=objects.OfType<hkbCharacterData>().Single();var strings=objects.OfType<hkbCharacterStringData>().Single();
            Need(ReferenceEquals(data.m_stringData,strings),"Unexpected character string-data owner");
            Need(strings.m_luaFiles.SequenceEqual(p.ExpectedLuaFiles,StringComparer.Ordinal),"Retained Lua owner/order differs");
            Scalar("hkbCharacterStringData.name",strings.m_name!,from,s=>strings.m_name=s);
            string rig=inverse?Replace(p.ExpectedRigName,p.SourceCharacter,p.TargetCharacter):p.ExpectedRigName;
            Scalar("hkbCharacterStringData.rigName",strings.m_rigName!,rig,s=>strings.m_rigName=s);
            Scalar("hkbCharacterStringData.behaviorFilename",strings.m_behaviorFilename!,@"Behaviors\"+from+".hkt",s=>strings.m_behaviorFilename=s);
        }else{
            Need(role=="behavior","Unknown entry role");
            var graph=objects.OfType<hkbBehaviorGraph>().Single();
            var machine=objects.OfType<hkbStateMachine>().Single(m=>m.m_name==from+".sm");
            Need(!objects.OfType<hkbNode>().Any(n=>n.m_name==to+".sm") && graph.m_name!=to+".hkb","Recipient graph identity already occupied");
            Scalar("hkbBehaviorGraph.name",graph.m_name!,from+".hkb",s=>graph.m_name=s);
            Scalar("hkbStateMachine.name",machine.m_name!,from+".sm",s=>machine.m_name=s);
        }
        // Retained Lua filenames may intentionally retain the former resource ID.
        foreach(var (path,value) in Strings(Root(objects)).Where(s=>s.Value.Contains(from,StringComparison.Ordinal)))
            Need(role=="character"&&path.Contains(".m_luaFiles[",StringComparison.Ordinal),"Undeclared source identity remains at "+role+":"+path+" = "+value);
        return changes;
    }
    public static int Run(string registryPath,string policyPath,string outputDirectory,string reportPath){
        registryPath=Path.GetFullPath(registryPath);policyPath=Path.GetFullPath(policyPath);
        outputDirectory=Path.GetFullPath(outputDirectory);reportPath=Path.GetFullPath(reportPath);
        var p=JsonSerializer.Deserialize<Policy>(File.ReadAllText(policyPath),Json)??throw new InvalidDataException("Null relocation policy");
        Need(p.Schema=="EldenNR.CharacterResourceEntriesRelocate.v1","Unexpected character-resource relocation schema");
        Need(Regex.IsMatch(p.SourceCharacter,@"^c[0-9]{4}$")&&Regex.IsMatch(p.TargetCharacter,@"^c[0-9]{4}$")&&p.SourceCharacter!=p.TargetCharacter,"Distinct explicit character IDs required");
        Need(p.SharedBehaviorFilenames.Count>0&&p.SharedBehaviorFilenames.Distinct(StringComparer.Ordinal).Count()==p.SharedBehaviorFilenames.Count
            &&p.SharedBehaviorFilenames.All(s=>s.StartsWith(@"Behaviors\",StringComparison.Ordinal)&&s.EndsWith(".hkt",StringComparison.Ordinal)
                &&!s.Contains(p.SourceCharacter,StringComparison.Ordinal)&&!s.Contains(p.TargetCharacter,StringComparison.Ordinal)),"Explicit distinct shared behavior closure required");
        Need(p.ExpectedLuaFiles.Count>0&&p.ExpectedProjectSourcePath.Contains(@"\"+p.SourceCharacter+@"\"+p.SourceCharacter+".hkp",StringComparison.Ordinal)
            &&p.ExpectedRigName.Contains(@"\"+p.SourceCharacter+@"\",StringComparison.Ordinal),"Explicit project/rig/Lua preimages required");
        var entries=new[]{(Role:"project",Id:7000300,Input:p.Project),(Role:"character",Id:7000400,Input:p.Character),(Role:"behavior",Id:7000500,Input:p.Behavior)};
        string[] inputs=entries.Select(x=>Path.GetFullPath(x.Input.Path)).Append(registryPath).Append(policyPath).ToArray();
        Need(inputs.Distinct(StringComparer.OrdinalIgnoreCase).Count()==inputs.Length,"Distinct source inputs required");
        Need(!Directory.Exists(outputDirectory)&&!File.Exists(outputDirectory)&&!File.Exists(reportPath)&&!Directory.Exists(reportPath),"Fresh output directory and report required");
        Need(!reportPath.Equals(outputDirectory,StringComparison.OrdinalIgnoreCase)
            &&!entries.Any(x=>reportPath.Equals(Path.Combine(outputDirectory,x.Id+"_"+p.TargetCharacter+".hkx"),StringComparison.OrdinalIgnoreCase)),"Report overlaps a generated entry");
        Need(!inputs.Any(x=>x.StartsWith(outputDirectory+Path.DirectorySeparatorChar,StringComparison.OrdinalIgnoreCase)
            ||x.Equals(reportPath,StringComparison.OrdinalIgnoreCase)),"Relocation output overlaps an input");
        Need(Hash(registryPath)==p.ExpectedRegistrySha256,"Registry hash mismatch");
        foreach(var entry in entries)Need(entry.Input.ObjectCount>0&&Hash(entry.Input.Path)==entry.Input.Sha256,entry.Role+" input hash/count contract mismatch");
        var serializer=new HavokBinarySerializer(HavokTypeRegistry.Load(registryPath));
        var plans=new List<(string Role,int Id,Input Input,List<IHavokObject> Objects,List<Change> Changes)>();
        foreach(var entry in entries){
            var objects=serializer.ReadAllObjects(entry.Input.Path).ToList();
            Need(objects.Count==entry.Input.ObjectCount,entry.Role+" object count mismatch");
            var changes=Apply(entry.Role,objects,p,false);
            plans.Add((entry.Role,entry.Id,entry.Input,objects,changes));
        }
        Need(plans.Sum(x=>x.Changes.Count)==8,"Expected exactly eight owned string fields");
        var receipts=new List<object>();var pending=new List<(string Path,string Final)>();
        Directory.CreateDirectory(outputDirectory);
        try{
            foreach(var plan in plans){
                string output=Path.Combine(outputDirectory,plan.Id+"_"+p.TargetCharacter+".hkx"),temp=output+".pending";
                pending.Add((temp,output));serializer.Write((IHavokObject)Root(plan.Objects),temp);
                var readback=serializer.ReadAllObjects(temp).ToList();EqualTypes(plan.Objects,readback);
                Compare(Root(plan.Objects),Root(readback),plan.Role+".planned",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
                Apply(plan.Role,readback,p,true);
                var original=serializer.ReadAllObjects(plan.Input.Path).ToList();EqualTypes(original,readback);
                Compare(Root(original),Root(readback),plan.Role+".inverse",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
                receipts.Add(new{role=plan.Role,memberId=plan.Id,input=Path.GetFullPath(plan.Input.Path),inputSha256=plan.Input.Sha256,
                    output,outputSha256=Hash(temp),objectCount=original.Count,typeInventory=Types(original),changes=plan.Changes,
                    fullTypedReadback=true,fullTypedInverse=true,referenceSharingPreserved=true});
            }
            Need(Hash(registryPath)==p.ExpectedRegistrySha256&&entries.All(x=>Hash(x.Input.Path)==x.Input.Sha256),"Source changed during relocation");
            foreach(var item in pending)File.Move(item.Path,item.Final);
            Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
            File.WriteAllText(reportPath,JsonSerializer.Serialize(new{schema=p.Schema,status="CHARACTER_RESOURCE_ENTRIES_RELOCATE_PASS",sourceCharacter=p.SourceCharacter,
                targetCharacter=p.TargetCharacter,registry=registryPath,registrySha256=p.ExpectedRegistrySha256,entries=receipts,
                ownedStringFields=8,luaFilesPreserved=p.ExpectedLuaFiles,sharedBehaviorFilenamesPreserved=p.SharedBehaviorFilenames,
                originalSourcesUnchanged=true,gameplayVerified=false,boundary="Three private entry graphs only; shared core bytes and the enclosing Binder are caller-owned."},Json));
            Console.WriteLine("CHARACTER_RESOURCE_ENTRIES_RELOCATE_PASS|Entries=3|OwnedStringFields=8|Report="+reportPath);return 0;
        }finally{foreach(var item in pending)if(File.Exists(item.Path))File.Delete(item.Path);}
    }
}
