// Offline semantic EMEVD merge/roundtrip verifier; uses only local files and SoulsFormats.
using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using SoulsFormats;

static class Program
{
    static string Hash(byte[] bytes)=>Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();
    static object Instruction(EMEVD.Instruction i)=>new{bank=i.Bank,id=i.ID,layer=i.Layer,args=Convert.ToHexString(i.ArgData)};
    static object Event(EMEVD.Event e,int? prefix=null)=>new{id=e.ID,rest=(int)e.RestBehavior,instructions=e.Instructions.Take(prefix??e.Instructions.Count).Select(Instruction).ToArray(),parameters=e.Parameters.Select(p=>new{p.InstructionIndex,p.TargetStartByte,p.SourceStartByte,p.ByteCount,p.UnkID}).ToArray()};
    static string Fingerprint(EMEVD.Event e,int? prefix=null)=>Hash(JsonSerializer.SerializeToUtf8Bytes(Event(e,prefix)));
    static void Need(bool condition,string message){if(!condition)throw new InvalidDataException(message);}
    static int Main(string[] args)
    {
        try{
            if(args.Length>=2&&args[0]=="dump"){
                var f=EMEVD.Read(args[1]);long[] selected=args.Skip(2).Select(long.Parse).ToArray();Console.WriteLine(JsonSerializer.Serialize(f.Events.Where(e=>selected.Length==0||selected.Contains(e.ID)).Select(e=>Event(e)),new JsonSerializerOptions{WriteIndented=true}));return 0;
            }
            if(args.Length!=5||(args[0]!="abyss-phase1"&&args[0]!="abyss-phase2"&&args[0]!="abyss-phase2-successor"&&args[0]!="abyss-thunder"))throw new ArgumentException("usage: abyss-phase1|abyss-phase2|abyss-phase2-successor|abyss-thunder <effective-common> <delta-common> <allocation.json> <report.json> | dump <emevd> [IDs]");
            string input=Path.GetFullPath(args[1]),output=Path.GetFullPath(args[2]);Need(!String.Equals(input,output,StringComparison.OrdinalIgnoreCase),"Source must remain read-only");
            byte[] before=File.ReadAllBytes(input);var source=EMEVD.Read(before);var original=source.Events.ToDictionary(e=>e.ID,e=>Fingerprint(e));var order=source.Events.Select(e=>e.ID).ToArray();int initCount=source.Events.Single(e=>e.ID==0).Instructions.Count;
            byte[] strings=(byte[])source.StringData.Clone();long[] links=source.LinkedFileOffsets.ToArray();
            using var allocation=JsonDocument.Parse(File.ReadAllText(args[3],Encoding.UTF8));bool successor=args[0]=="abyss-phase2-successor";Need(args[0]=="abyss-phase1"||source.Events.Any(e=>e.ID==12539000),"Shared combat provider absent");
            var desired=args[0]=="abyss-phase1"?Abyss.Build(allocation.RootElement):args[0]=="abyss-thunder"?AbyssPhase2.BuildThunder(allocation.RootElement):AbyssPhase2.Build(allocation.RootElement);
            if(args[0]=="abyss-thunder")Need(desired.All(e=>!original.ContainsKey(e.ID)),"天雷 event ID already present");
            var expected=desired.ToDictionary(e=>e.ID,e=>Fingerprint(e));
            if(successor)foreach(var existing in desired.Where(e=>original.ContainsKey(e.ID)))Need(original[existing.ID]==Fingerprint(existing),"Existing consumer differs: "+existing.ID);
            var additions=successor?desired.Where(e=>!original.ContainsKey(e.ID)).ToList():desired;
            if(successor)Need(additions.Count==49&&desired.Count==182,"Successor consumer count mismatch");
            Abyss.Append(source,additions);Directory.CreateDirectory(Path.GetDirectoryName(output)!);source.Write(output);
            var loaded=EMEVD.Read(output);Need(loaded.Events.Count==order.Length+additions.Count,"Roundtrip event count changed");Need(loaded.Events.Take(order.Length).Select(e=>e.ID).SequenceEqual(order),"Original event order changed");
            Need(loaded.StringData.SequenceEqual(strings)&&loaded.LinkedFileOffsets.SequenceEqual(links),"Original strings or linked-file offsets changed");
            foreach(var pair in original){var e=loaded.Events.Single(x=>x.ID==pair.Key);Need(Fingerprint(e,e.ID==0?initCount:null)==pair.Value,"Original event instructions/parameters changed: "+pair.Key);}
            foreach(var pair in expected)Need(Fingerprint(loaded.Events.Single(x=>x.ID==pair.Key))==pair.Value,"Consumer event roundtrip mismatch: "+pair.Key);
            var init=loaded.Events.Single(e=>e.ID==0);Need(init.Instructions.Count==initCount+additions.Count,"Initializer count mismatch");
            for(int i=0;i<additions.Count;++i){var ins=init.Instructions[initCount+i];Need(ins.Bank==2000&&ins.ID==0&&BitConverter.ToUInt32(ins.ArgData,4)==additions[i].ID,"Unexpected appended initializer");}
            Need(Hash(File.ReadAllBytes(input))==Hash(before),"Source changed while merging");
            string report=Path.GetFullPath(args[4]);Directory.CreateDirectory(Path.GetDirectoryName(report)!);
            var evidence=new{status="PASS",phase=args[0],scope="offline semantic merge and binary roundtrip only",source=input,sourceSha256=Hash(before),output,outputSha256=Hash(File.ReadAllBytes(output)),allocationSha256=Hash(File.ReadAllBytes(args[3])),originalEvents=order.Length,originalInstructionsPreserved=true,originalEventParametersPreserved=true,originalOrderPreserved=true,stringsAndLinkedFilesPreserved=true,initializersAppended=additions.Count,addedEvents=loaded.Events.Where(e=>expected.ContainsKey(e.ID)).Select(e=>Event(e)).ToArray(),excludedAuthorFeatures=new[]{"chain-down mirror 7513/7540","chain arena","hero/relic/stat/carrier events"},hostPublishPeriodSeconds=1.0,hubReset="outside-to-inside edge only",gameLaunched=false,coopTested=false};
            File.WriteAllText(report,JsonSerializer.Serialize(evidence,new JsonSerializerOptions{WriteIndented=true}),new UTF8Encoding(false));
            Console.WriteLine($"EVENT_MERGE_PASS original={order.Length} appended={additions.Count} source_preserved=true gameplay=false output={output}");return 0;
        }catch(Exception e){Console.Error.WriteLine("EVENT_MERGE_FAIL: "+e);return 1;}
    }
}
