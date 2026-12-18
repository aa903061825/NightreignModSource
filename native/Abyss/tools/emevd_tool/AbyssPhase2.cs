// Local-player consumers of the existing host-published N bank. No second authority or combat detector.
using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.Text.Json;
using System.Security.Cryptography;
using SoulsFormats;

static class AbyssPhase2
{
    sealed class Instructions : IDisposable
    {
        readonly JsonDocument schema;
        readonly Dictionary<(int,int),JsonElement> definitions = new();
        public Instructions(string path,string expectedHash)
        {
            var bytes=File.ReadAllBytes(path);
            if(!Convert.ToHexString(SHA256.HashData(bytes)).Equals(expectedHash,StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("Nightreign EMEDF identity changed");
            schema=JsonDocument.Parse(bytes);
            foreach(var bank in schema.RootElement.GetProperty("main_classes").EnumerateArray())
                foreach(var op in bank.GetProperty("instrs").EnumerateArray())
                    definitions.Add((bank.GetProperty("index").GetInt32(),op.GetProperty("index").GetInt32()),op);
        }
        public EMEVD.Instruction Make(int bank,int index,params object[] values)
        {
            var args=definitions[(bank,index)].GetProperty("args").EnumerateArray().ToArray();
            if(args.Length!=values.Length)throw new InvalidDataException($"EMEDF argument count {bank}/{index}");
            using var ms=new MemoryStream();using var writer=new BinaryWriter(ms);
            for(int i=0;i<args.Length;++i)
            {
                int type=args[i].GetProperty("type").GetInt32();
                int width=type switch{0 or 3=>1,1 or 4=>2,2 or 5 or 6=>4,_=>throw new InvalidDataException("Unsupported EMEDF argument type")};
                while(ms.Position%width!=0)writer.Write((byte)0);
                switch(type)
                {
                    case 0:writer.Write(Convert.ToByte(values[i]));break;
                    case 1:writer.Write(Convert.ToUInt16(values[i]));break;
                    case 2:writer.Write(Convert.ToUInt32(values[i]));break;
                    case 3:writer.Write(Convert.ToSByte(values[i]));break;
                    case 4:writer.Write(Convert.ToInt16(values[i]));break;
                    case 5:writer.Write(Convert.ToInt32(values[i]));break;
                    case 6:writer.Write(Convert.ToSingle(values[i]));break;
                }
            }
            while(ms.Position%4!=0)writer.Write((byte)0);
            return new EMEVD.Instruction(bank,index,ms.ToArray());
        }
        public void Dispose()=>schema.Dispose();
    }
    public static List<EMEVD.Event> Build(JsonElement config)
    {
        using var make=new Instructions(config.GetProperty("emedfPath").GetString()!,config.GetProperty("emedfSha256").GetString()!);
        EMEVD.Instruction I(int bank,int op,params object[] args)=>make.Make(bank,op,args);
        var flags=config.GetProperty("networkFlags").EnumerateArray().Select(x=>x.GetInt32()).ToArray();
        if(flags.Length!=157||flags.Distinct().Count()!=157)throw new InvalidDataException("Expected the committed full N bank");
        int version=config.GetProperty("versionFlag").GetInt32();
        int combat=config.GetProperty("combatMarker").GetInt32();
        if(combat!=12536009)throw new InvalidDataException("Unrecognized shared combat provider");
        var result=new List<EMEVD.Event>();
        foreach(var effect in config.GetProperty("effects").EnumerateArray())
        {
            int option=effect.GetProperty("optionIndex").GetInt32(),level=effect.GetProperty("layer").GetInt32();
            int id=effect.GetProperty("id").GetInt32();long eventId=effect.GetProperty("eventId").GetInt64();
            string kind=effect.GetProperty("kind").GetString()!;
            // level is the stored six-bit code (v + boostCap); a fully boosted two-way slider stores 0.
            if(option < -1||option>=21||level<0||level>63||(option<0&&level!=1))throw new InvalidDataException("Invalid effect consumer contract");
            var e=new EMEVD.Event(eventId,EMEVD.Event.RestBehaviorType.Restart);
            e.Instructions.Add(I(2000,2,0)); // local network execution on host and every client
            // Live AND condition: N mode, committed N packet, outside Roundtable, exact six-bit level.
            e.Instructions.Add(I(3,0,1,1,0,flags[0]));
            e.Instructions.Add(I(3,0,1,1,0,version));
            e.Instructions.Add(I(3,8,1,0,10,0,0,0));
            if(option>=0)
            {
                int first=1+option*6;
                if(flags[first]!=effect.GetProperty("firstNetworkFlag").GetInt32())throw new InvalidDataException("N position mismatch");
                for(int bit=0;bit<6;++bit)e.Instructions.Add(I(3,0,1,(level>>bit)&1,0,flags[first+bit]));
            }
            else e.Instructions.Add(I(3,0,1,1,0,effect.GetProperty("localGateFlag").GetInt32()));
            if(kind=="erosion")
            {
                // Existing shared detector only. Native one-shot HP-loss row separately carries the 5% condition.
                e.Instructions.Add(I(4,5,1,10000,combat,0,4,1.0f));
                e.Instructions.Add(I(4,2,1,10000,2,0.05f,4,1.0f));
                e.Instructions.Add(I(1000,1,1,0,1));
                e.Instructions.Add(I(2004,8,10000,id));
                e.Instructions.Add(I(1000,1,1,1,1));
                e.Instructions.Add(I(2004,21,10000,id));
                e.Instructions.Add(I(1001,0,1.0f));
            }
            else
            {
                // Do not repeatedly remove/re-add permanent max-HP effects. Reapply only after genuine removal/death.
                e.Instructions.Add(I(4,5,2,10000,id,1,4,1.0f));
                e.Instructions.Add(I(0,0,3,1,1));
                e.Instructions.Add(I(0,0,3,0,2));
                e.Instructions.Add(I(0,0,4,0,1));
                e.Instructions.Add(I(0,0,4,1,2));
                e.Instructions.Add(I(1000,1,1,0,3));
                e.Instructions.Add(I(2004,8,10000,id));
                e.Instructions.Add(I(1000,1,1,0,4));
                e.Instructions.Add(I(2004,21,10000,id));
                e.Instructions.Add(I(1001,0,0.25f));
            }
            e.Instructions.Add(I(1000,4,1));result.Add(e);
        }
        if(result.Select(x=>x.ID).Distinct().Count()!=result.Count)throw new InvalidDataException("Duplicate local consumer event");
        return result;
    }
    // 天雷 (option slot 7): the local player carries the storm effect only while N selects it and the shared
    // combat marker is present. Add/clear on edges only, so the effect's own behavior timer is never reset.
    public static List<EMEVD.Event> BuildThunder(JsonElement config)
    {
        using var make=new Instructions(config.GetProperty("emedfPath").GetString()!,config.GetProperty("emedfSha256").GetString()!);
        EMEVD.Instruction I(int bank,int op,params object[] args)=>make.Make(bank,op,args);
        var flags=config.GetProperty("networkFlags").EnumerateArray().Select(x=>x.GetInt32()).ToArray();
        if(flags.Length!=157||flags.Distinct().Count()!=157)throw new InvalidDataException("Expected the committed full N bank");
        int version=config.GetProperty("versionFlag").GetInt32(),combat=config.GetProperty("combatMarker").GetInt32();
        if(combat!=12536009)throw new InvalidDataException("Unrecognized shared combat provider");
        int option=config.GetProperty("optionIndex").GetInt32(),level=config.GetProperty("layer").GetInt32(),id=config.GetProperty("effectId").GetInt32();
        if(option!=7||level!=1)throw new InvalidDataException("天雷 is the one-way switch in option slot 7");
        int first=1+option*6;
        if(flags[first]!=config.GetProperty("firstNetworkFlag").GetInt32())throw new InvalidDataException("N position mismatch");
        var e=new EMEVD.Event(config.GetProperty("eventId").GetInt64(),EMEVD.Event.RestBehaviorType.Restart);
        e.Instructions.Add(I(2000,2,0));
        e.Instructions.Add(I(3,0,1,1,0,flags[0]));
        e.Instructions.Add(I(3,0,1,1,0,version));
        e.Instructions.Add(I(3,8,1,0,10,0,0,0));
        for(int bit=0;bit<6;++bit)e.Instructions.Add(I(3,0,1,(level>>bit)&1,0,flags[first+bit]));
        e.Instructions.Add(I(4,5,1,10000,combat,1,4,1.0f));
        e.Instructions.Add(I(4,5,2,10000,id,1,4,1.0f));
        e.Instructions.Add(I(0,0,3,1,1));
        e.Instructions.Add(I(0,0,3,0,2));
        e.Instructions.Add(I(0,0,4,0,1));
        e.Instructions.Add(I(0,0,4,1,2));
        e.Instructions.Add(I(1000,1,1,0,3));
        e.Instructions.Add(I(2004,8,10000,id));
        e.Instructions.Add(I(1000,1,1,0,4));
        e.Instructions.Add(I(2004,21,10000,id));
        e.Instructions.Add(I(1001,0,0.25f));
        e.Instructions.Add(I(1000,4,1));
        return new List<EMEVD.Event>{e};
    }
}
