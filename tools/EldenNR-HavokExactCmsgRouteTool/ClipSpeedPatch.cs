using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Text.Json;
namespace EldenNR.HavokExactCmsgRouteTool;
internal sealed record ClipSpeedChange(string ClipName, string AnimationName, float ExpectedSpeed, float Speed, int ExpectedClipCount, List<string> ExpectedConsumerNames);
internal sealed record ClipSpeedPolicy(string Schema, string ExpectedTargetSha256, string ExpectedRegistrySha256, List<ClipSpeedChange> Changes);
internal static partial class Program
{
    private static int PatchClipSpeeds(string registryPath, string inputPath, string policyPath, string outputPath, string reportPath)
    {
        string registryFile=FullFile(registryPath,"Registry"), input=FullFile(inputPath,"Input"), output=Path.GetFullPath(outputPath), report=Path.GetFullPath(reportPath);
        if(new[]{input,output,report}.Distinct(StringComparer.OrdinalIgnoreCase).Count()!=3 || File.Exists(output)) throw new InvalidDataException("Distinct paths and new output required.");
        var p=JsonSerializer.Deserialize<ClipSpeedPolicy>(File.ReadAllText(FullFile(policyPath,"Policy")),new JsonSerializerOptions{PropertyNameCaseInsensitive=true}) ?? throw new InvalidDataException("Empty policy.");
        if(p.Schema!="EldenNR.HavokExactCmsgRouteTool.ClipSpeedPolicy.v1" || p.Changes.Count==0 || p.Changes.Select(x=>(x.ClipName,x.AnimationName)).Distinct().Count()!=p.Changes.Count) throw new InvalidDataException("Invalid schema or repeated selectors.");
        RequireHash(Sha256File(input),p.ExpectedTargetSha256,"Input");RequireHash(Sha256File(registryFile),p.ExpectedRegistrySha256,"Registry");
        var registry=HavokTypeRegistry.Load(registryFile);var graph=LoadGraph(registry,input,"Target");int count=0;
        foreach(var c in p.Changes)
        {
            if(!float.IsFinite(c.Speed)||c.Speed<=0||!float.IsFinite(c.ExpectedSpeed)||c.ExpectedSpeed<=0||c.Speed==c.ExpectedSpeed) throw new InvalidDataException("Invalid speed.");
            var clips=graph.Objects.OfType<hkbClipGenerator>().Where(x=>x.m_name==c.ClipName&&x.m_animationName==c.AnimationName).ToArray();
            if(c.ExpectedClipCount<1||clips.Length!=c.ExpectedClipCount||clips.Any(x=>BitConverter.SingleToInt32Bits(x.m_playbackSpeed)!=BitConverter.SingleToInt32Bits(c.ExpectedSpeed)||x.m_variableBindingSet!=null)) throw new InvalidDataException("Count, preimage or variable binding mismatch: "+c.ClipName);
            var consumers=graph.Objects.OfType<CustomManualSelectorGenerator>().Where(n=>n.m_generators.Any(g=>clips.Any(x=>ReferenceEquals(x,g)))).Select(n=>n.m_name).Distinct().OrderBy(x=>x,StringComparer.Ordinal);
            if(!consumers.SequenceEqual(c.ExpectedConsumerNames.Distinct().OrderBy(x=>x,StringComparer.Ordinal))) throw new InvalidDataException("Consumer mismatch: "+c.ClipName);
            foreach(var clip in clips)clip.m_playbackSpeed=c.Speed;count+=clips.Length;
        }
        Directory.CreateDirectory(Path.GetDirectoryName(output)!);Directory.CreateDirectory(Path.GetDirectoryName(report)!);
        string temp=output+".speed-tmp",inverse=output+".inverse-tmp",comparison=report+".complete-graph.json";
        if(File.Exists(temp)||File.Exists(inverse))throw new InvalidDataException("Temporary path occupied.");
        try
        {
            using(var stream=File.Create(temp))new HavokBinarySerializer(registry).Write(graph.Root,stream);
            var back=LoadGraph(registry,temp,"Readback");
            foreach(var c in p.Changes)
            {
                var clips=back.Objects.OfType<hkbClipGenerator>().Where(x=>x.m_name==c.ClipName&&x.m_animationName==c.AnimationName).ToArray();
                if(clips.Length!=c.ExpectedClipCount||clips.Any(x=>BitConverter.SingleToInt32Bits(x.m_playbackSpeed)!=BitConverter.SingleToInt32Bits(c.Speed)))throw new InvalidDataException("Speed readback failed.");
                foreach(var clip in clips)clip.m_playbackSpeed=c.ExpectedSpeed;
            }
            using(var stream=File.Create(inverse))new HavokBinarySerializer(registry).Write(back.Root,stream);
            CompareComplete(registryFile,input,inverse,comparison);
            using var check=JsonDocument.Parse(File.ReadAllText(comparison));if(!check.RootElement.GetProperty("equal").GetBoolean())throw new InvalidDataException("Inverse complete typed graph differs.");
            RequireHash(Sha256File(input),p.ExpectedTargetSha256,"Protected input");File.Move(temp,output);
            File.WriteAllText(report,JsonSerializer.Serialize(new{schema="EldenNR.HavokExactCmsgRouteTool.ClipSpeedReport.v1",status="PASS",input,output,outputSha256=Sha256File(output),changedClipObjects=count,changes=p.Changes,completeTypedInverseVerified=true,comparisonReport=comparison},new JsonSerializerOptions{WriteIndented=true}));
            Console.WriteLine("ClipSpeedPatch|PASS|Objects="+count);return 0;
        }
        finally{if(File.Exists(temp))File.Delete(temp);if(File.Exists(inverse))File.Delete(inverse);}
    }
}
