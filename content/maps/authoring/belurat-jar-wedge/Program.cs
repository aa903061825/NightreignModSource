using SoulsFormats;
using System.Collections;
using System.Numerics;
using System.Reflection;
using System.Text;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;
using CC=SoulsFormats.MSB_NR.Part.ConnectCollision;

static partial class Check {
 static string[] tiles=["m60_42_36_60","m60_42_37_60","m60_43_36_60","m60_43_37_60"];
 static string D,B,MapDir;
 static string dest(CC c)=> $"m{c.MapID[0]:D2}_{c.MapID[1]:D2}_{c.MapID[2]:D2}_{c.MapID[3]:D2}";
 static void Need(bool test,string why){if(!test)throw new Exception(why);}
 static string Hash(string path)=>Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path))).ToLowerInvariant();
 static Dictionary<Type,FieldInfo[]> fields=new();
 static FieldInfo[] Fields(Type t){
   if(!fields.ContainsKey(t)){
     var f=new List<FieldInfo>();
     for(var b=t;b!=null;b=b.BaseType) f.AddRange(b.GetFields(BindingFlags.Public|BindingFlags.NonPublic|BindingFlags.DeclaredOnly|BindingFlags.Instance));
     fields[t]=f.ToArray();
   }
   return fields[t];
 }
 static void Visit(object obj,string path,Action<string,object> check){
    if(obj==null){check(path,null);return;}
    Type t=obj.GetType();
    if(t.IsPrimitive||t.IsEnum||obj is string){check(path,obj);return;}
    if(obj is IEnumerable seq){
      int i=0;foreach(object q in seq) Visit(q,path+"["+(i++)+"]",check);
      check(path+".Count",i);return;
    }
    foreach(var f in Fields(t)) Visit(f.GetValue(obj),path+"."+f.Name.Replace("k__BackingField","").Trim('<','>'),check);
 }
 static MSB_NR Map(string t)=>MSB_NR.Read(Path.Combine(MapDir,t+".msb.dcx"));
 static void Main(string[] args){
   D=Path.GetFullPath(args[1]); MapDir=Path.Combine(D,"head");
   Directory.SetCurrentDirectory(AppContext.BaseDirectory);
   System.Diagnostics.Process.GetCurrentProcess().PriorityClass=System.Diagnostics.ProcessPriorityClass.BelowNormal;
   Run(args);
 }
 static partial void Run(string[] args);
}
