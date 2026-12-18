using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Text.Json;
using static CmsgOffsetWrapper;

internal static partial class CmsgConstantRoutes
{
    record LogicalRepairNode(string NodeName,string SourceNode,int ExpectedOffsetType,int ExpectedSourceAnimationId,int PrivateAnimationId,List<string> ExpectedClipNames,List<int>? PreserveTaePrefixClasses=null);
    record LogicalRepairPolicy(string Schema,string ExpectedRegistrySha256,string ExpectedInputSha256,string NameSuffix,List<LogicalRepairNode> Nodes);
    static LogicalRepairPolicy LoadLogicalRepair(string registryPath,string inputPath,string policyPath){
        var p=JsonSerializer.Deserialize<LogicalRepairPolicy>(File.ReadAllText(policyPath),new JsonSerializerOptions{PropertyNameCaseInsensitive=true})!;
        Need(p.Schema=="EldenNR.CmsgDynamicLogicalNamesRepair.v1","logical repair schema");
        Need(Hash(registryPath)==p.ExpectedRegistrySha256&&Hash(inputPath)==p.ExpectedInputSha256,"logical repair input hash mismatch");
        Need(System.Text.RegularExpressions.Regex.IsMatch(p.NameSuffix,@"^_[A-Za-z0-9_]{1,64}$"),"logical repair name suffix");
        Need(p.Nodes.Count>0&&p.Nodes.Select(n=>n.NodeName).Distinct().Count()==p.Nodes.Count&&p.Nodes.Select(n=>n.SourceNode).Distinct().Count()==p.Nodes.Count,"logical repair node dimensions");
        return p;
    }
    static (CustomManualSelectorGenerator Source,CustomManualSelectorGenerator Target,List<hkbGenerator> Expected) LogicalRepairPair(List<IHavokObject> objects,LogicalRepairNode n,string suffix){
        Need(n.ExpectedOffsetType is 13 or 14 or 16&&n.NodeName!=n.SourceNode,"logical repair exact dynamic owner");
        var nodes=objects.OfType<CustomManualSelectorGenerator>();
        var source=nodes.Single(x=>x.m_name==n.SourceNode);var target=nodes.Single(x=>x.m_name==n.NodeName);
        Need((int)source.m_offsetType==n.ExpectedOffsetType&&(int)target.m_offsetType==n.ExpectedOffsetType&&source.m_animId==n.ExpectedSourceAnimationId&&target.m_animId==n.PrivateAnimationId,"logical repair CMSG preimage");
        Need(source.m_generators.Select(g=>g.m_name).SequenceEqual(n.ExpectedClipNames),"logical repair ordered clip-name preimage");
        var expected=DynamicLogicalClips(source,n.PrivateAnimationId,suffix,n.PreserveTaePrefixClasses);
        return(source,target,expected);
    }
    static object LogicalRepairManifest(LogicalRepairNode n,CustomManualSelectorGenerator source,List<hkbGenerator> expected){
        return new{n.NodeName,n.SourceNode,n.ExpectedOffsetType,OldLocal=n.ExpectedSourceAnimationId,PrivateLocal=n.PrivateAnimationId,
            Clips=source.m_generators.Cast<hkbClipGenerator>().Zip(expected.Cast<hkbClipGenerator>()).Select(pair=>new{
                OriginalName=pair.First.m_name,PrivateLogicalName=pair.Second.m_name,
                OriginalNativeArgTaeId=NativeArgTaeIdFromName(pair.First.m_name!),SelectedNativeArgTaeId=NativeArgTaeIdFromName(pair.Second.m_name!),
                PreservedTaePrefix=pair.First.m_name!.AsSpan(0,11).SequenceEqual(pair.Second.m_name!.AsSpan(0,11)),
                PhysicalAnimation=pair.First.m_animationName,InternalAnimationId=pair.First.m_animationInternalId,
                PlaybackSpeedBits=BitConverter.SingleToInt32Bits(pair.First.m_playbackSpeed),Bindings=pair.First.m_variableBindingSet,
                NativeLogicalNamePrefix=pair.Second.m_name!.Substring(0,11)})};
    }
    public static int InspectDynamicLogicalRepair(string registryPath,string inputPath,string policyPath,string reportPath){
        var p=LoadLogicalRepair(registryPath,inputPath,policyPath);var objects=new HavokBinarySerializer(HavokTypeRegistry.Load(registryPath)).ReadAllObjects(inputPath).ToList();
        var statuses=new List<bool>();var manifests=new List<object>();
        foreach(var n in p.Nodes){
            var (source,target,expected)=LogicalRepairPair(objects,n,p.NameSuffix);
            bool legacy=target.m_generators.Count==source.m_generators.Count&&target.m_generators.Zip(source.m_generators).All(pair=>ReferenceEquals(pair.First,pair.Second));
            if(!legacy){
                VerifyDynamicClipIdentity(source,target);
                Compare(expected,target.m_generators,"logical repair present:"+n.NodeName,new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
            }
            statuses.Add(!legacy);manifests.Add(LogicalRepairManifest(n,source,expected));
        }
        Need(statuses.All(x=>x)||statuses.All(x=>!x),"logical repair partial state");
        Need(Hash(inputPath)==p.ExpectedInputSha256,"logical repair input changed");
        var status=statuses[0]?"ALREADY_PRESENT":"ABSENT";
        File.WriteAllText(reportPath,JsonSerializer.Serialize(new{status,inputSha256=p.ExpectedInputSha256,Nodes=manifests,Writes=0,NativeContract="hkbNode.name(+48) -> CMSG.argTaeId(+EC); bounded static contract, not gameplay",Gameplay="PENDING"},new JsonSerializerOptions{WriteIndented=true,IncludeFields=true}));
        Console.WriteLine($"Dynamic logical clip repair: {status}; {p.Nodes.Count} owned nodes");return 0;
    }
    public static int RepairDynamicLogicalNames(string registryPath,string inputPath,string policyPath,string outputPath,string reportPath){
        var p=LoadLogicalRepair(registryPath,inputPath,policyPath);
        Need(!File.Exists(outputPath)&&!File.Exists(outputPath+".pending"),"logical repair output exists");
        var registry=HavokTypeRegistry.Load(registryPath);var ser=new HavokBinarySerializer(registry);var objects=ser.ReadAllObjects(inputPath).ToList();
        var pairs=p.Nodes.Select(n=>(Node:n,Pair:LogicalRepairPair(objects,n,p.NameSuffix))).ToList();
        foreach(var (n,pair) in pairs){
            Need(pair.Target.m_generators.Count==pair.Source.m_generators.Count&&pair.Target.m_generators.Zip(pair.Source.m_generators).All(x=>ReferenceEquals(x.First,x.Second)),"logical repair requires exact legacy shared clips: "+n.NodeName);
            Need(pair.Expected.All(c=>!objects.OfType<hkbNode>().Any(x=>x.m_name==c.m_name)),"logical repair private clip name occupied");
        }
        foreach(var (_,pair) in pairs)pair.Target.m_generators=pair.Expected;
        string pending=outputPath+".pending";ser.Write((IHavokObject)Root(objects),pending);
        var actual=new HavokBinarySerializer(registry).ReadAllObjects(pending).ToList();
        Compare(Root(objects),Root(actual),"logical-repair-complete-planned-root",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
        foreach(var n in p.Nodes){
            var (source,target,expected)=LogicalRepairPair(actual,n,p.NameSuffix);VerifyDynamicClipIdentity(source,target);
            Compare(expected,target.m_generators,"logical-repair-private-clips:"+n.NodeName,new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
            // Inverse projection restores the exact original clip object identities.
            target.m_generators=new(source.m_generators);
        }
        var before=new HavokBinarySerializer(registry).ReadAllObjects(inputPath).ToList();
        Compare(Root(before),Root(actual),"logical-repair-original-root-after-restoring-shared-clips",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
        Need(Hash(inputPath)==p.ExpectedInputSha256&&Hash(registryPath)==p.ExpectedRegistrySha256,"logical repair inputs changed");
        File.Move(pending,outputPath);
        File.WriteAllText(reportPath,JsonSerializer.Serialize(new{Status="TYPED_PLANNED_GRAPH_READBACK_PASS",InputSha256=p.ExpectedInputSha256,OutputSha256=Hash(outputPath),
            Nodes=pairs.Select(x=>LogicalRepairManifest(x.Node,x.Pair.Source,x.Pair.Expected)),AllOriginalGraphFieldsAndSharingRestoredByInverse=true,
            OnlyOwnedChildListsAndNewLogicalClipNamesChanged=true,PhysicalAnimationsTablesPlaybackAndBindingsPreserved=true,
            NativeContract="hkbNode.name(+48) -> CMSG.argTaeId(+EC); bounded static contract, not gameplay",Gameplay="PENDING"},new JsonSerializerOptions{WriteIndented=true,IncludeFields=true}));
        Console.WriteLine($"Dynamic logical clip repair={p.Nodes.Count}; complete write/reopen and inverse sharing PASS");return 0;
    }
}
