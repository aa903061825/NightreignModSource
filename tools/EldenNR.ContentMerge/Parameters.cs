using System.Text;
using System.Text.Json;
using SoulsFormats;
using SoulsFormats.Cryptography;
using static System.Buffers.Binary.BinaryPrimitives;

namespace EldenNR.ContentMerge;

public sealed partial class Engine
{
    sealed record Field(string Name,int Bit,int Size);
    sealed record Layout(string Type,int Version,int Width,Field[] Fields);
    sealed record Spec(int Bytes,int? Original,int? Final,int Append,int Replace);
    sealed record Row(int Id,ReadOnlyMemory<byte> Data,long Label);
    static readonly Lazy<Dictionary<string,Layout>> Layouts = new(() =>
    {
        using var f=typeof(Engine).Assembly.GetManifestResourceStream("NR.fields")!;
        return JsonSerializer.Deserialize<Dictionary<string,Layout>>(f,Json)!;
    });

    static void Parameters(Work w,string[] changes,string input,string? dest)
    {
        Check(changes.Contains("params.json"),"Missing params.json");
        var tables=Read<Dictionary<string,Spec>>(w.Input("params.json"));
        Check(tables.Count>0 && tables.Count+1==changes.Length,"Table/CSV count");
        // The DCX header is inside the regulation envelope. Bind the game codec before parsing it.
        w.Codec.RequireOodle();
        var b=RegulationDecryptor.DecryptERNRRegulation(input);
        foreach(var (name,spec) in tables)
        {
            w.Unit=name;
            string csv="params/"+name+".csv";
            Check(changes.Contains(csv),"Missing "+csv);
            var f=Member(b,name+".param");
            if(!Layouts.Value.TryGetValue(name,out var layout)) throw new InvalidDataException("Unknown NR PARAMDEF");
            f.Bytes=EditTable(w,name,f.Bytes,w.Input(csv),spec,layout);
        }
        w.Unit="regulation readback";
        if(dest==null) return;
        // Explicit NR selector: the convenience EncryptERNRRegulation in this net8 fork selects ER.
        // The keyed writer uses a zero IV, CBC/PKCS7 and the original BND4.Compression.
        RegulationDecryptor.EncryptRegulationWithKey(dest,b,RegulationDecryptor.RegulationKey.EldenRingNightreign);
        using(var stream=File.Open(dest,FileMode.Open,FileAccess.ReadWrite,FileShare.None)) stream.Flush(true);
        var actual=RegulationDecryptor.DecryptERNRRegulation(dest);
        Check(actual.Compression.Type==b.Compression.Type,"Changed DCX type");
        CompareBinder(b,actual);
        w.Add("tablesVerified",b.Files.Count);
    }

    static byte[] EditTable(Work w,string name,byte[] data,string csv,Spec spec,Layout layout)
    {
        int width=spec.Bytes, n=ReadUInt16LittleEndian(data.AsSpan(10)), end=ReadInt32LittleEndian(data);
        Check(layout.Width==width && ReadInt16LittleEndian(data.AsSpan(8))==layout.Version &&
            end==checked(64+(24+width)*n) && end<data.Length && ReadInt32LittleEndian(data.AsSpan(16))==end &&
            ReadInt64LittleEndian(data.AsSpan(48))==64+24*n &&
            data.AsSpan(44,4).SequenceEqual(new byte[]{0,0x85,7,0}) &&
            data.AsSpan(end).StartsWith(Encoding.ASCII.GetBytes(layout.Type+"\0")),"NR row layout changed");
        Check(spec.Append>=0 && spec.Replace>=0 && (long)n+spec.Append<=65535,
            $"Row limit 65535: {n} + {spec.Append} = {(long)n+spec.Append}");
        var rows=new Dictionary<int,List<Row>>();
        for(int j=0;j<n;j++)
        {
            var hdr=data.AsSpan(64+j*24,24); int id=ReadInt32LittleEndian(hdr);
            int at=64+24*n+j*width;
            long label=ReadInt64LittleEndian(hdr[16..]);
            Check(ReadInt32LittleEndian(hdr[4..])==0 && ReadInt64LittleEndian(hdr[8..])==at &&
                (label==0 || label>=end && label<data.Length),"Unexpected row header #"+j);
            if(!rows.TryGetValue(id,out var list)) rows.Add(id,list=[]);
            list.Add(new(id,data.AsMemory(at,width),label));
        }
        var initial=rows.ToDictionary(x=>x.Key,x=>x.Value.Count);
        var last=new Dictionary<int,int>();
        int adds=0,edits=0,line=1;
        using var reader=new StreamReader(csv,Utf8);
        Check(reader.ReadLine()=="id,index,operation,hex","Expected id,index,operation,hex");
        while(reader.ReadLine() is {} text)
        {
            if((++line&255)==0) w.Token.ThrowIfCancellationRequested();
            w.Unit=$"{name} CSV:{line}";
            var p=text.Split(',');
            Check(p.Length==4 && p[3].Length==width*2,"Bad row or hex width");
            int id=int.Parse(p[0],System.Globalization.CultureInfo.InvariantCulture);
            int index=int.Parse(p[1],System.Globalization.CultureInfo.InvariantCulture);
            string key=$"{name}/{id}/{index}";
            w.Unit=key+" CSV:"+line;
            Check(index>=0,"Negative index");
            if(!rows.TryGetValue(id,out var group)) rows.Add(id,group=[]);
            var value=Convert.FromHexString(p[3]);
            if(p[2]=="append")
            {
                // The first index belongs to the author's baseline. It does not address a live row.
                if(last.TryGetValue(id,out int previous)) Check(index==(long)previous+1,"Non-consecutive append");
                else if(w.Capture) Check(index==group.Count,"Wrong authoring group size");
                // A new ID must still be free, otherwise the game reads the other row. Extending a group needs the group.
                else if((index==0)!=(group.Count==0)) w.Fail($"{name}/{id}",index==0?"ID taken":"Row group no longer exists");
                last[id]=index;
                Check(n+(++adds)<=65535,"Row limit 65535");
                group.Add(new(id,value,0));
            }
            else
            {
                Check(p[2]=="replace" && index<initial.GetValueOrDefault(id),"Missing original row or unknown operation");
                Row cur=group[index];
                byte[] original=Convert.FromHexString(w.Guard(key,()=>Convert.ToHexString(cur.Data.Span)));
                Check(original.Length==width,"Original width");
                byte[] merged=cur.Data.ToArray();
                foreach(var field in layout.Fields)
                {
                    if(EqualBits(field,original,value) || EqualBits(field,merged,value)) continue;
                    if(!EqualBits(field,original,merged))
                    {
                        byte[] ours=Bits(field,merged);
                        if(!w.Keep(key+"/"+field.Name,key,"Both changed "+field.Name,ours,()=>Value(field,ours))) continue;
                    }
                    for(int bit=field.Bit;bit<field.Bit+field.Size;bit++)
                    {
                        int pos=bit>>3, mask=1<<(bit&7);
                        merged[pos]=(byte)((merged[pos]&~mask)|(value[pos]&mask));
                    }
                }
                group[index]=cur with {Data=merged};
                edits++;
            }
        }
        Check(adds==spec.Append && edits==spec.Replace,"CSV counts differ from params.json");
        int count=n+adds;
        if(w.Capture) Check((spec.Original??n)==n && (spec.Final??count)==count,"Wrong authoring table count");
        w.Add("append",adds); w.Add("replace",edits); w.Add("rows."+name,count);
        if(w.Capture) return data;
        int delta=checked(adds*(width+24));
        byte[] output=new byte[checked(data.Length+delta)];
        data.AsSpan(0,64).CopyTo(output);
        WriteInt32LittleEndian(output,end+delta);
        WriteUInt16LittleEndian(output.AsSpan(10),(ushort)count);
        WriteInt32LittleEndian(output.AsSpan(16),end+delta);
        int body=64+24*count;
        WriteInt64LittleEndian(output.AsSpan(48),body);
        int offset=64;
        foreach(var id in rows.Keys.Order())
        foreach(var row in rows[id])
        {
            var h=output.AsSpan(offset,24);
            WriteInt32LittleEndian(h,row.Id);
            WriteInt64LittleEndian(h[8..],body);
            WriteInt64LittleEndian(h[16..],row.Label==0?0:row.Label+delta);
            row.Data.Span.CopyTo(output.AsSpan(body,width));
            offset+=24; body+=width;
        }
        data.AsSpan(end).CopyTo(output.AsSpan(body));
        return output;
    }
    static byte[] Bits(Field f,byte[] row)
    {
        var o=new byte[(f.Size+7)/8];
        for(int i=0;i<f.Size;i++) if((row[(f.Bit+i)>>3]>>((f.Bit+i)&7)&1)!=0) o[i>>3]|=(byte)(1<<(i&7));
        return o;
    }
    // The field list has no types: 32 bits are shown both ways.
    static string Value(Field f,byte[] v) => f.Size==32 ? $"{ReadInt32LittleEndian(v)} / {ReadSingleLittleEndian(v):R}" :
        f.Size<=16 ? (v.Length==1?v[0]:ReadUInt16LittleEndian(v)).ToString() : Convert.ToHexString(v);
    static bool EqualBits(Field f,byte[] a,byte[] b)
    {
        if(((f.Bit|f.Size)&7)==0)
            return a.AsSpan(f.Bit/8,f.Size/8).SequenceEqual(b.AsSpan(f.Bit/8,f.Size/8));
        for(int i=f.Bit;i<f.Bit+f.Size;i++) if(((a[i>>3]^b[i>>3])&(1<<(i&7)))!=0) return false;
        return true;
    }
}
