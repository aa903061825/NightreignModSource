using HKLib.hk2018;
using System.Numerics;
static partial class Check {
 static void Diagnostic(){
 var bank=ReadBank(Bank(baseMap,tiles[3],'l'));var ser=Ser(bank);
 var entry=bank.Files.Single(f=>f.Name.EndsWith("_433700.hkx.dcx"));
 var objs=ser.ReadAllObjects(new MemoryStream(SoulsFormats.DCX.Decompress(entry.Bytes).ToArray()));
 foreach(var shape in objs.OfType<hknpCompressedMeshShape>()){
 var t=((hknpCompressedMeshShapeData)shape.m_data).m_meshTree;
 Console.WriteLine($"sec={t.m_sections.Count} packed={t.m_packedVertices.Count} shared={t.m_sharedVertices.Count} vs={t.m_sharedVerticesIndex.Count} prims={t.m_primitives.Count}");
 int n=0;
 foreach(var s in t.m_sections){
 var p=s.m_firstPackedVertexIndex;var q=s.m_firstSharedVertexIndex;
 var a=s.m_firstPrimitiveIndex;
 Console.Write($"{n++} {p} +{s.m_numPackedVertices} {q} {a} +{s.m_numPrimitives} ");
 var prim=t.m_primitives.Skip((int)a).Take(s.m_numPrimitives).SelectMany(x=>x.m_indices).ToArray();
 int mx=prim.Max();
 Console.WriteLine($"max={mx} total={q+mx-s.m_numPackedVertices+1}, vertices={string.Join(",",prim.Take(8))}");
 }
 }
 }
}
