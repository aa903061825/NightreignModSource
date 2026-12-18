using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Text.Json;
using static CmsgOffsetWrapper;

// Read-only semantic counterpart of constant-cmsg-routes. It makes the maintained
// constructor reusable and idempotent in shared-owner component composition.
internal static partial class CmsgConstantRoutes
{
    public static int Inspect(string registryPath,string inputPath,string policyPath,string reportPath)
    {
        var p=JsonSerializer.Deserialize<Policy>(File.ReadAllText(policyPath),new JsonSerializerOptions{PropertyNameCaseInsensitive=true})!;
        Need(p.Schema=="EldenNR.CmsgConstantRoutes.v1","schema");
        Need(p.NameSuffix is not null && System.Text.RegularExpressions.Regex.IsMatch(p.NameSuffix,@"^(?:_[A-Za-z0-9_]{1,64})?$"),"generated name suffix");
        Need(Hash(registryPath)==p.ExpectedRegistrySha256&&Hash(inputPath)==p.ExpectedInputSha256,"input hash mismatch");
        Need(p.SelectorCount>0&&p.SelectorCount<=32&&p.Nodes.Count>0&&p.Nodes.Select(x=>x.Name).Distinct().Count()==p.Nodes.Count,"policy dimensions");
        var registry=HavokTypeRegistry.Load(registryPath);
        var objects=new HavokBinarySerializer(registry).ReadAllObjects(inputPath).ToList();
        var graph=objects.OfType<hkbBehaviorGraph>().Single();var data=graph.m_data!;var strings=data.m_stringData!;var initials=data.m_variableInitialValues!;
        var nodes=objects.OfType<CustomManualSelectorGenerator>().ToLookup(x=>x.m_name);
        var manuals=objects.OfType<hkbManualSelectorGenerator>().ToLookup(x=>x.m_name);
        int vi=strings.m_variableNames.IndexOf(p.VariableName),ti=strings.m_variableNames.IndexOf(p.VariableTemplate);
        Need(ti>=0&&strings.m_variableNames.Count(x=>x==p.VariableName)<2,"variable identity");
        if(p.Nodes.Any(n=>n.DynamicAnimationId.HasValue))Need(data.m_variableInfos[ti].m_type is hkbVariableInfo.VariableType.VARIABLE_TYPE_INT8 or hkbVariableInfo.VariableType.VARIABLE_TYPE_INT16 or hkbVariableInfo.VariableType.VARIABLE_TYPE_INT32,"dynamic-copy selector template must be a signed integer");
        if(p.Nodes.Any(n=>n.DynamicAnimationId.HasValue))Need(data.m_variableBounds[ti].m_min.m_value<=0&&data.m_variableBounds[ti].m_max.m_value>=1,"dynamic-copy selector template excludes branches zero/one");
        Need(data.m_variableInfos.Count==strings.m_variableNames.Count&&data.m_variableBounds.Count==strings.m_variableNames.Count&&initials.m_wordVariableValues.Count==strings.m_variableNames.Count,"variable metadata dimensions");
        Need(!p.ReuseExistingVariable||vi>=0,"existing route variable missing");
        // A declared extension may add a complete absent set of wrappers to an
        // existing variable. Partial sets still reject; all present sets must
        // pass the same exact semantic verification as ordinary route reuse.
        bool absentExtension=p.ReuseExistingVariable&&p.Nodes.All(spec=>!manuals[spec.Name+p.NameSuffix+"_ExactRouteSwitch"].Any());
        if(absentExtension)foreach(var spec in p.Nodes){
            Need(spec.SpeedCopyVariable==null,"existing-variable extension does not support speed-copy");
            if(spec.DynamicAnimationId.HasValue)Need(!nodes[spec.Name+p.NameSuffix+"_ExactRoute_1"].Any(),"partial dynamic node in existing-variable extension");
            foreach(var route in spec.Routes)Need(!nodes[spec.Name+p.NameSuffix+"_ExactRoute_"+route.Selector].Any(),"partial constant node in existing-variable extension");
        }
        bool hasRoutes=vi>=0&&!absentExtension;
        var speedIndices=SpeedIndices(p,data,false);
        if(vi>=0){
            Compare(data.m_variableInfos[ti],data.m_variableInfos[vi],"variable-info",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
            Compare(data.m_variableBounds[ti],data.m_variableBounds[vi],"variable-bounds",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
            Need(initials.m_wordVariableValues[vi].m_value==0,"variable initial value");
        }
        int routes=0;
        foreach(var spec in p.Nodes){
            var original=nodes[spec.Name].Where(x=>(int)x.m_offsetType==spec.ExpectedOffsetType && (spec.ExpectedAnimationId==null || x.m_animId==spec.ExpectedAnimationId)).Single();
            Need((spec.DynamicAnimationId.HasValue||spec.SpeedCopyVariable!=null||spec.Routes.Count>0)&&spec.Routes.Select(x=>x.Selector).Distinct().Count()==spec.Routes.Count,"duplicate route");
            var dynamicCopy=spec.DynamicAnimationId.HasValue?DynamicCopy(original,spec,p):null;
            var wrapped=manuals[spec.Name+p.NameSuffix+"_ExactRouteSwitch"].ToList();
            if(!hasRoutes){
                Need(wrapped.Count==0,"partial wrapper without variable");
                if(dynamicCopy!=null)Need(!nodes[dynamicCopy.m_name].Any(),"partial dynamic node without wrapper");
                foreach(var route in spec.Routes)Need(!nodes[spec.Name+p.NameSuffix+"_ExactRoute_"+route.Selector].Any(),"partial constant node without variable");
            } else {
                Need(wrapped.Count==1,"wrapper identity");var wrapper=wrapped[0];
                Need(wrapper.m_selectedGeneratorIndex==0&&!wrapper.m_selectedIndexCanChangeAfterActivate&&wrapper.m_indexSelector==null,"wrapper selection semantics");
                Need(wrapper.m_generators.Count==p.SelectorCount+1&&ReferenceEquals(wrapper.m_generators[0],original),"original branch not preserved");
                Need(wrapper.m_variableBindingSet!=null&&wrapper.m_variableBindingSet.m_indexOfBindingToEnable==-1&&wrapper.m_variableBindingSet.m_bindings.Count==1,"wrapper binding dimensions");
                var binding=wrapper.m_variableBindingSet.m_bindings.Single();
                Need(binding.m_memberPath=="selectedGeneratorIndex"&&binding.m_variableIndex==vi&&binding.m_bitIndex==-1&&binding.m_bindingType==hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE,"wrapper variable binding");
                for(int i=1;i<=p.SelectorCount;i++)if(!(i==1&&(spec.SpeedCopyVariable!=null||dynamicCopy!=null))&&!spec.Routes.Any(x=>x.Selector==i))Need(ReferenceEquals(wrapper.m_generators[i],original),"unused selector did not retain original branch");
                if(dynamicCopy!=null){Need(ReferenceEquals(nodes[dynamicCopy.m_name].Single(),wrapper.m_generators[1]),"dynamic-copy node identity");Compare(dynamicCopy,wrapper.m_generators[1],"dynamic-copy:"+spec.Name,new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));var actualCopy=wrapper.m_generators[1] as CustomManualSelectorGenerator??throw new InvalidDataException("dynamic-copy private CMSG missing");VerifyDynamicClipIdentity(original,actualCopy);routes++;}
                if(spec.SpeedCopyVariable!=null){var expected=SpeedCopy(original,spec,p,speedIndices,IsLegacySpeedCopy(original,wrapper.m_generators[1],spec,p));Compare(expected,wrapper.m_generators[1],"speed-copy:"+spec.Name,new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));}
            }
            foreach(var route in spec.Routes){
                Need(route.Selector>0&&route.Selector<=p.SelectorCount,"selector range");
                Need(System.Text.RegularExpressions.Regex.IsMatch(route.LogicalAnimation,@"^a\d{3,4}_\d{6}$")&&System.Text.RegularExpressions.Regex.IsMatch(route.PhysicalAnimation,@"^a\d{3,4}_\d{6}$"),"animation format");
                int delimiter=route.LogicalAnimation.IndexOf('_'); int logical=checked(int.Parse(route.LogicalAnimation.AsSpan(1,delimiter-1))*1000000+int.Parse(route.LogicalAnimation.AsSpan(delimiter+1)));
                Need(spec.PermitStageRemap||logical%1000000==original.m_animId,"stage mismatch");
                Need(Hash(route.PhysicalPath)==route.PhysicalSha256,"physical carrier hash");var privateBasePose=ResolveBasePose(route,original);
                var template=route.TemplateNode==spec.Name ? original : nodes[route.TemplateNode].Single();
                var source=template.m_generators.OfType<hkbClipGenerator>().Single(c=>c.m_name==route.TemplateClip);
                if(hasRoutes){
                    var wrapper=wrapped.Single();var fixedNode=wrapper.m_generators[route.Selector] as CustomManualSelectorGenerator;
                    Need(fixedNode!=null&&ReferenceEquals(nodes[spec.Name+p.NameSuffix+"_ExactRoute_"+route.Selector].Single(),fixedNode),"constant route node identity");
                    var expectedClip=Copy(source);expectedClip.m_name=route.LogicalAnimation+"_hkx"+p.NameSuffix+"_ExactRoute";expectedClip.m_animationName=route.PhysicalAnimation;
                    BindSpeed(expectedClip,route,speedIndices);
                    BindStartTime(expectedClip,route);
                    string table=@"..\..\..\..\..\Model\chr\"+route.CharacterId+@"\hkx\"+route.PhysicalAnimation.Split('_')[0]+@"\"+route.PhysicalAnimation+".hkx";
                    int ai=strings.m_animationNames.IndexOf(table);Need(ai>=0,"physical animation table entry missing");expectedClip.m_animationInternalId=checked((short)ai);
                    var expected=Copy(original);expected.m_name=spec.Name+p.NameSuffix+"_ExactRoute_"+route.Selector;expected.m_offsetType=(CustomManualSelectorGenerator.OffsetType)0;expected.m_animId=logical;expected.m_generators=[expectedClip];expected.m_isBasePoseAnim=privateBasePose;
                    Compare(expected,fixedNode!,"constant-route:"+spec.Name+":"+route.Selector,new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
                }
                routes++;
            }
        }
        Need(Hash(inputPath)==p.ExpectedInputSha256,"input changed during inspection");
        var status=hasRoutes?"ALREADY_PRESENT":"ABSENT";
        File.WriteAllText(reportPath,JsonSerializer.Serialize(new{status,inputSha256=p.ExpectedInputSha256,variable=p.VariableName,variableIndex=vi,wrappers=p.Nodes.Count,routes,writes=0,verification="TYPED_VARIABLE_BINDING_AND_EXACT_CONSTANT_ROUTE_READBACK",gameplayTested=false},new JsonSerializerOptions{WriteIndented=true}));
        Console.WriteLine($"Constant routes {p.VariableName}: {status}; {p.Nodes.Count} typed wrappers");return 0;
    }
}
