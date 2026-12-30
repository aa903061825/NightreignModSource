using Microsoft.Win32.SafeHandles;
using System.Runtime.InteropServices;
using System.Text.Json;

namespace EldenNR.ContentMerge;

public sealed partial class Engine
{
    // A last-write timestamp alone is unsafe: installers and our own recovery preserve it.
    // Local NTFS exposes a separate change time and a persistent file ID. Other volumes use SHA-256 directly.
    sealed class Fingerprints : IDisposable
    {
        [StructLayout(LayoutKind.Sequential)]
        struct BasicInfo { public long Created,Accessed,Written,Changed; public uint Attributes; }
        [StructLayout(LayoutKind.Sequential)]
        struct Identity { public ulong Volume,Low,High; }
        [DllImport("kernel32.dll",EntryPoint="GetFileInformationByHandleEx")]
        static extern bool GetBasic(SafeFileHandle handle,int info,out BasicInfo data,uint bytes);
        [DllImport("kernel32.dll",EntryPoint="GetFileInformationByHandleEx")]
        static extern bool GetId(SafeFileHandle handle,int info,out Identity data,uint bytes);
        readonly Dictionary<string,bool> drives=new(IgnoreCase);
        readonly Dictionary<string,string> prior;
        readonly Dictionary<string,string> current=new();
        readonly FileStream lease;
        readonly string index;
        public long Bytes { get; private set; }
        public int Hits { get; private set; }

        public Fingerprints(string bucket,string id)
        {
            index=Safe(bucket,"hashes-"+Sha(Utf8.GetBytes(id))+".json");
            lease=new FileStream(Safe(bucket,Path.GetFileName(index)+".lock"),FileMode.OpenOrCreate,FileAccess.ReadWrite,FileShare.None);
            try
            {
                prior=File.Exists(index)?Read<Dictionary<string,string>>(index):new();
            }
            catch(Exception e) when(e is InvalidDataException or JsonException or System.Text.DecoderFallbackException)
            { prior=new(); } // An unreadable memo never authorizes a hit. Rehash every file.
            catch { lease.Dispose(); throw; }
        }
        string? Stamp(FileStream file)
        {
            if(!OperatingSystem.IsWindows()) return null;
            string root=Path.GetPathRoot(file.Name)!;
            if(!drives.TryGetValue(root,out bool ok))
            {
                var drive=new DriveInfo(root);
                drives[root]=ok=drive.DriveType==DriveType.Fixed && drive.DriveFormat=="NTFS";
            }
            if(!ok || !GetBasic(file.SafeFileHandle,0,out var b,(uint)Marshal.SizeOf<BasicInfo>()) ||
                !GetId(file.SafeFileHandle,18,out var id,(uint)Marshal.SizeOf<Identity>()) || b.Changed<=0 ||
                (id.Low|id.High)==0) return null;
            return $"{root}|{id.Volume:x}/{id.High:x}/{id.Low:x}/{b.Created:x}/{b.Written:x}/{b.Changed:x}/{file.Length:x}";
        }
        public string Digest(string path)
        {
            using var f=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.Read,1,FileOptions.SequentialScan);
            var stamp=Stamp(f);
            if(stamp!=null && (current.TryGetValue(stamp,out var known) || prior.TryGetValue(stamp,out known)) &&
                known is { Length:64 } && known.All(Uri.IsHexDigit))
            {
                Hits++;
                return current[stamp]=known;
            }
            string hash=Hash(f);
            Bytes+=f.Length;
            if(stamp!=null) current[stamp]=hash;
            return hash;
        }
        public void Commit()
        {
            if(prior.Count==current.Count && current.All(p=>prior.GetValueOrDefault(p.Key)==p.Value)) return;
            string temp=index+".new";
            if(File.Exists(temp)) { Plain(temp); File.Delete(temp); }
            Save(temp,JsonSerializer.SerializeToUtf8Bytes(current,Json));
            File.Move(temp,index,true);
        }
        public void Dispose()=>lease.Dispose();
    }
}
