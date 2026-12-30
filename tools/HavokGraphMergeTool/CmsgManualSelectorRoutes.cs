using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Text.Json;
using static CmsgOffsetWrapper;

internal static partial class CmsgConstantRoutes
{
    record ManualRoutesPolicy(string Schema,string ExpectedRegistrySha256,string ExpectedInputSha256,
        string SelectorName,string VariableName,List<string> ExpectedChildren,List<Node> Nodes,string NameSuffix,
        bool AppendMissingPhysicalAnimations=false);

    public static int AppendManualRoutes(string registryPath,string inputPath,string policyPath,string outputPath,string reportPath)
    {
        var p=JsonSerializer.Deserialize<ManualRoutesPolicy>(File.ReadAllText(policyPath),new JsonSerializerOptions{PropertyNameCaseInsensitive=true})!;
        Need(p.Schema=="EldenNR.CmsgManualSelectorRoutes.v1","manual route schema");
        Need(Hash(registryPath)==p.ExpectedRegistrySha256&&Hash(inputPath)==p.ExpectedInputSha256,"input hash mismatch");
        Need(!File.Exists(outputPath)&&!File.Exists(outputPath+".pending"),"output already exists");
        Need(System.Text.RegularExpressions.Regex.IsMatch(p.NameSuffix,@"^_[A-Za-z0-9_]{1,64}$"),"route name suffix");
        var registry=HavokTypeRegistry.Load(registryPath);var ser=new HavokBinarySerializer(registry);
        var objects=ser.ReadAllObjects(inputPath).ToList();var graph=objects.OfType<hkbBehaviorGraph>().Single();
        var strings=graph.m_data!.m_stringData!;
        var selector=objects.OfType<hkbManualSelectorGenerator>().Single(x=>x.m_name==p.SelectorName);
        Need(selector.m_indexSelector==null&&selector.m_generators.Select(x=>x.m_name).SequenceEqual(p.ExpectedChildren),"manual child preimage");
        int vi=strings.m_variableNames.IndexOf(p.VariableName);
        Need(vi>=0&&strings.m_variableNames.Count(x=>x==p.VariableName)==1,"existing variable identity");
        var bindings=selector.m_variableBindingSet?.m_bindings;
        Need(bindings?.Count==1&&bindings[0].m_memberPath=="selectedGeneratorIndex"&&bindings[0].m_variableIndex==vi
            &&bindings[0].m_bitIndex==-1&&bindings[0].m_bindingType==hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE,"existing selector variable binding");
        var routes=p.Nodes.SelectMany(n=>n.Routes.Select(r=>(Node:n,Route:r))).OrderBy(x=>x.Route.Selector).ToList();
        Need(routes.Count>0&&p.Nodes.Select(x=>x.Name).Distinct().Count()==p.Nodes.Count
            &&routes.Select(x=>x.Route.Selector).SequenceEqual(Enumerable.Range(p.ExpectedChildren.Count,routes.Count)),"append-only selector indices");
        Need(graph.m_data.m_variableBounds[vi].m_max.m_value>=p.ExpectedChildren.Count+routes.Count-1,"existing variable bound");
        var nodes=objects.OfType<CustomManualSelectorGenerator>().ToLookup(x=>x.m_name);
        var evidence=new List<object>();
        int originalAnimationCount=strings.m_animationNames.Count;
        var addedAnimations=new List<string>();
        foreach(var item in routes)
        {
            var spec=item.Node;var route=item.Route;
            Need(spec.DynamicAnimationId==null&&spec.SpeedCopyVariable==null&&route.PlaybackSpeedVariable==null,"manual append does not add speed variables or dynamic action clones");
            var original=nodes[spec.Name].Where(x=>(int)x.m_offsetType==spec.ExpectedOffsetType
                &&(spec.ExpectedAnimationId==null||x.m_animId==spec.ExpectedAnimationId)).Single();
            Need(selector.m_generators.Take(p.ExpectedChildren.Count).Any(x=>ReferenceEquals(x,original)),"source is not an existing selector child");
            Need(System.Text.RegularExpressions.Regex.IsMatch(route.LogicalAnimation,@"^a\d{3,4}_\d{6}$")
                &&System.Text.RegularExpressions.Regex.IsMatch(route.PhysicalAnimation,@"^a\d{3,4}_\d{6}$"),"animation format");
            if(p.AppendMissingPhysicalAnimations)Need(route.PhysicalAnimation==route.LogicalAnimation
                &&System.Text.RegularExpressions.Regex.IsMatch(route.PhysicalAnimation,@"^a\d{3}_\d{6}$"),"private carrier animation identity");
            int delimiter=route.LogicalAnimation.IndexOf('_');
            int logical=checked(int.Parse(route.LogicalAnimation.AsSpan(1,delimiter-1))*1000000+int.Parse(route.LogicalAnimation.AsSpan(delimiter+1)));
            Need(spec.PermitStageRemap||logical%1000000==original.m_animId,"stage mismatch");
            Need(Hash(route.PhysicalPath)==route.PhysicalSha256,"physical carrier hash");
            var template=route.TemplateNode==spec.Name?original:nodes[route.TemplateNode].Single();
            var source=template.m_generators.OfType<hkbClipGenerator>().Single(x=>x.m_name==route.TemplateClip);
            var clip=Copy(source);clip.m_name=route.LogicalAnimation+"_hkx"+p.NameSuffix+"_ExactRoute";
            clip.m_animationName=route.PhysicalAnimation;BindStartTime(clip,route);
            string table=@"..\..\..\..\..\Model\chr\"+route.CharacterId+@"\hkx\"+route.PhysicalAnimation.Split('_')[0]+@"\"+route.PhysicalAnimation+".hkx";
            int ai=strings.m_animationNames.IndexOf(table);
            // ported clips are listed by their bare name (a857_040000): the same existing entry, not a new one
            if(ai<0&&strings.m_animationNames.Count(x=>x==route.PhysicalAnimation)==1)ai=strings.m_animationNames.IndexOf(route.PhysicalAnimation);
            if(ai<0){
                Need(p.AppendMissingPhysicalAnimations&&route.PhysicalAnimation==route.LogicalAnimation
                    &&System.Text.RegularExpressions.Regex.IsMatch(route.PhysicalAnimation,@"^a\d{3}_\d{6}$"),
                    "manual append requires an existing physical animation table entry or an explicit same-identity private carrier");
                ai=strings.m_animationNames.Count;Need(ai<=short.MaxValue,"animation table index overflow");
                strings.m_animationNames.Add(table);addedAnimations.Add(table);
            }
            clip.m_animationInternalId=checked((short)ai);
            var fixedNode=Copy(original);fixedNode.m_name=spec.Name+p.NameSuffix+"_ExactRoute_"+route.Selector;
            Need(!objects.OfType<hkbNode>().Any(x=>x.m_name==fixedNode.m_name||x.m_name==clip.m_name),"private node name occupied");
            fixedNode.m_offsetType=(CustomManualSelectorGenerator.OffsetType)0;fixedNode.m_animId=logical;
            fixedNode.m_generators=[clip];fixedNode.m_isBasePoseAnim=ResolveBasePose(route,original);
            selector.m_generators.Add(fixedNode);
            evidence.Add(new{Source=spec.Name,route.Selector,route.LogicalAnimation,route.PhysicalAnimation,route.PhysicalSha256});
        }
        ser.Write((IHavokObject)Root(objects),outputPath+".pending");
        var actual=new HavokBinarySerializer(registry).ReadAllObjects(outputPath+".pending").ToList();
        Compare(Root(objects),Root(actual),"planned-root",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
        var actualSelector=actual.OfType<hkbManualSelectorGenerator>().Single(x=>x.m_name==p.SelectorName);
        Need(actualSelector.m_generators.Count==p.ExpectedChildren.Count+routes.Count,"serialized append count");
        actualSelector.m_generators.RemoveRange(p.ExpectedChildren.Count,routes.Count);
        var actualStrings=actual.OfType<hkbBehaviorGraph>().Single().m_data!.m_stringData!;
        Need(actualStrings.m_animationNames.Count==originalAnimationCount+addedAnimations.Count
            &&actualStrings.m_animationNames.Skip(originalAnimationCount).SequenceEqual(addedAnimations),"declared animation table append readback");
        actualStrings.m_animationNames.RemoveRange(originalAnimationCount,addedAnimations.Count);
        var unchanged=new HavokBinarySerializer(registry).ReadAllObjects(inputPath).ToList();
        Compare(Root(unchanged),Root(actual),"original-root-after-removing-declared-routes",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
        Need(Hash(inputPath)==p.ExpectedInputSha256&&Hash(registryPath)==p.ExpectedRegistrySha256,"inputs changed");
        File.Move(outputPath+".pending",outputPath);
        File.WriteAllText(reportPath,JsonSerializer.Serialize(new{Status="TYPED_PLANNED_GRAPH_READBACK_PASS",InputSha256=p.ExpectedInputSha256,
            OutputSha256=Hash(outputPath),Selector=p.SelectorName,Variable=p.VariableName,Routes=evidence,
            AllOriginalGraphFieldsAndSharingPreservedAfterRemovingDeclaredRoutes=true,OriginalNameAndVariableTablesUnchanged=true,
            AddedPhysicalAnimationTableEntries=addedAnimations,OriginalAnimationTablePreservedAfterRemovingDeclaredEntries=true,
            Gameplay="PENDING"},new JsonSerializerOptions{WriteIndented=true}));
        Console.WriteLine($"Manual selector routes appended={routes.Count}; complete typed preservation PASS");return 0;
    }
}
