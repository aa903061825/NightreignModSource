using System;
using System.IO;
using System.Text;
using System.Runtime.InteropServices;

// Uses the installed Windows SDK DXC COM ABI from um/dxcapi.h. No network/SDK acquisition.
public static class DxcBridge {
  [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int Create(ref Guid cls, ref Guid iid, out IntPtr ptr);
  [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate uint Release(IntPtr self);
  [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate IntPtr BufferPointer(IntPtr self);
  [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate UIntPtr BufferSize(IntPtr self);
  [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int BlobFile(IntPtr self, [MarshalAs(UnmanagedType.LPWStr)] string file, IntPtr cp, out IntPtr blob);
  [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int Assemble(IntPtr self, IntPtr blob, out IntPtr result);
  [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int Validate(IntPtr self, IntPtr blob, uint flags, out IntPtr result);
  [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int Status(IntPtr self, out int status);
  [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int GetBlob(IntPtr self, out IntPtr blob);
  static T Slot<T>(IntPtr ptr, int slot) where T:Delegate {
    return Marshal.GetDelegateForFunctionPointer<T>(Marshal.ReadIntPtr(Marshal.ReadIntPtr(ptr), slot*IntPtr.Size));
  }
  static void Check(int hr) { if(hr<0) Marshal.ThrowExceptionForHR(hr); }
  static void Drop(IntPtr ptr) { if(ptr!=IntPtr.Zero) Slot<Release>(ptr,2)(ptr); }
  static byte[] Bytes(IntPtr ptr) {
    if(ptr==IntPtr.Zero) return Array.Empty<byte>();
    int count=checked((int)Slot<BufferSize>(ptr,4)(ptr).ToUInt64());
    byte[] bytes=new byte[count];Marshal.Copy(Slot<BufferPointer>(ptr,3)(ptr),bytes,0,count);return bytes;
  }
  static IntPtr Instance(IntPtr module,string cls,string iid) {
    var create=Marshal.GetDelegateForFunctionPointer<Create>(NativeLibrary.GetExport(module,"DxcCreateInstance"));
    Guid c=Guid.Parse(cls),i=Guid.Parse(iid);IntPtr ptr;Check(create(ref c,ref i,out ptr));return ptr;
  }
  static IntPtr Result(IntPtr result,string operation) {
    int status;Check(Slot<Status>(result,3)(result,out status));
    if(status<0){IntPtr err;Check(Slot<GetBlob>(result,5)(result,out err));try{throw new InvalidDataException(operation+": "+Encoding.UTF8.GetString(Bytes(err)));}finally{Drop(err);}}
    IntPtr blob;Check(Slot<GetBlob>(result,4)(result,out blob));if(blob==IntPtr.Zero)throw new InvalidDataException(operation+": empty blob");return blob;
  }
  [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int LoadContainer(IntPtr self, IntPtr blob);
  [UnmanagedFunctionPointer(CallingConvention.StdCall)] delegate int AddPart(IntPtr self, uint fourCC, IntPtr blob);
  public static void AssembleAndValidate(string sdkDir,string input,string output) { AssembleAndValidate(sdkDir,input,output,null); }
  public static void AssembleAndValidate(string sdkDir,string input,string output,string rootSignature) {
    if(!File.Exists(input))throw new FileNotFoundException(input);
    if(File.Exists(output))throw new IOException("Refusing overwrite: "+output);
    IntPtr compiler=NativeLibrary.Load(Path.Combine(sdkDir,"dxcompiler.dll"));
    IntPtr validatorModule=NativeLibrary.Load(Path.Combine(sdkDir,"dxil.dll"));
    IntPtr library=IntPtr.Zero,assembler=IntPtr.Zero,validator=IntPtr.Zero,source=IntPtr.Zero,op=IntPtr.Zero,blob=IntPtr.Zero,vop=IntPtr.Zero,signed=IntPtr.Zero;
    try {
      library=Instance(compiler,"6245D6AF-66E0-48FD-80B4-4D271796748C","e5204dc7-d18c-4c3c-bdfb-851673980fe7");
      assembler=Instance(compiler,"D728DB68-F903-4F80-94CD-DCCF76EC7151","091f7a26-1c1f-4948-904b-e6e3a8a771d5");
      validator=Instance(validatorModule,"8CA3E215-F728-4CF3-8CDD-88AF917587A1","A6E82BD2-1FD7-4826-9811-2857E797F49A");
      Check(Slot<BlobFile>(library,5)(library,input,IntPtr.Zero,out source));
      Check(Slot<Assemble>(assembler,3)(assembler,source,out op));blob=Result(op,"assemble");
      if(rootSignature!=null) {
        IntPtr builder=IntPtr.Zero,rs=IntPtr.Zero,bop=IntPtr.Zero,repacked=IntPtr.Zero;
        try {
          builder=Instance(compiler,"94134294-411f-4574-b4d0-8741e25240d2","334b1f50-2292-4b35-99a1-25588d8c17fe");
          Check(Slot<BlobFile>(library,5)(library,rootSignature,IntPtr.Zero,out rs));
          Check(Slot<LoadContainer>(builder,3)(builder,blob));
          Check(Slot<AddPart>(builder,4)(builder,0x30535452,rs));
          Check(Slot<GetBlob>(builder,6)(builder,out bop));
          repacked=Result(bop,"root-signature container");Drop(blob);blob=repacked;repacked=IntPtr.Zero;
        } finally {Drop(repacked);Drop(bop);Drop(rs);Drop(builder);}
      }
      Check(Slot<Validate>(validator,3)(validator,blob,0,out vop));signed=Result(vop,"validate");
      var bytes=Bytes(signed);if(bytes.Length<32 || Encoding.ASCII.GetString(bytes,0,4)!="DXBC")throw new InvalidDataException("Invalid shader container");
      Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(output)));File.WriteAllBytes(output,bytes);
    } finally {Drop(signed);Drop(vop);Drop(blob);Drop(op);Drop(source);Drop(validator);Drop(assembler);Drop(library);}
  }
}
