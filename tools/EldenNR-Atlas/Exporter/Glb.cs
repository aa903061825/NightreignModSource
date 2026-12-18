using System.Numerics;
using System.Runtime.InteropServices;
using System.Text.Json;
using Dict=System.Collections.Generic.Dictionary<string,object>;

readonly record struct Pose(Vector3 P, Quaternion Q, Vector3 S) {
    public Matrix4x4 Local=>Matrix4x4.CreateScale(S)*Matrix4x4.CreateFromQuaternion(Q)*Matrix4x4.CreateTranslation(P);
    public static Vector3 Flip(Vector3 v)=>new(-v.X,v.Y,v.Z);
    public static Quaternion Flip(Quaternion q)=>Quaternion.Normalize(new(q.X,-q.Y,-q.Z,q.W));
    public static Pose From(HKLib.hk2018.hkQsTransform p)=>new(new(-p.m_translation.X,p.m_translation.Y,p.m_translation.Z),Flip(p.m_rotation),new(p.m_scale.X,p.m_scale.Y,p.m_scale.Z));
    public static float[] V(Vector3 v)=>[v.X,v.Y,v.Z];
    public static float[] M(Matrix4x4 m)=>[m.M11,m.M12,m.M13,m.M14,m.M21,m.M22,m.M23,m.M24,m.M31,m.M32,m.M33,m.M34,m.M41,m.M42,m.M43,m.M44];
}

// System.Numerics uses row vectors. Its row-major bytes are glTF column-major data.
sealed class Glb {
    readonly MemoryStream bin=new();
    readonly List<object> views=[],accessors=[],materials=[],images=[],textures=[],channels=[],samplers=[];
    readonly List<Dict> nodes=[];
    readonly List<List<int>> children=[];
    public readonly List<object> Primitives=[];
    readonly Dict doc=new() {["asset"]=new {version="2.0",generator="EldenNR-Atlas"},["scene"]=0,["scenes"]=new[]{new{nodes=new[]{0}}}};
    public Glb(){Node("root",-1);}
    int View(ReadOnlySpan<byte> data) {
        while(bin.Length%4!=0)bin.WriteByte(0);
        views.Add(new {buffer=0,byteOffset=bin.Position,byteLength=data.Length});
        bin.Write(data);
        return views.Count-1;
    }
    public int Data<T>(T[] values,string type,int component=5126,int size=1,float[]? min=null,float[]? max=null,bool normalized=false) where T:unmanaged {
        var a=new Dict {["bufferView"]=View(MemoryMarshal.AsBytes(values.AsSpan())),["componentType"]=component,["count"]=values.Length/size,["type"]=type};
        if(min!=null){a["min"]=min;a["max"]=max!;}
        if(normalized)a["normalized"]=true;
        accessors.Add(a);
        return accessors.Count-1;
    }
    public int Node(string name,int parent,Pose? pose=null) {
        int i=nodes.Count;
        var n=new Dict {["name"]=name};
        if(pose is Pose p){
            n["translation"]=Pose.V(p.P);n["rotation"]=new[]{p.Q.X,p.Q.Y,p.Q.Z,p.Q.W};n["scale"]=Pose.V(p.S);
        }
        if(parent>=0)children[parent].Add(i);
        children.Add([]);nodes.Add(n);return i;
    }
    public void Rig(HKLib.hk2018.hkaSkeleton sk,bool skin) {
        var world=new Matrix4x4[sk.m_bones.Count];
        for(int i=0;i<world.Length;i++) {
            int parent=sk.m_parentIndices[i];
            var pose=Pose.From(sk.m_referencePose[i]);
            if(parent>=i)throw new InvalidDataException("Invalid skeleton topology");
            Node(sk.m_bones[i].m_name!,parent+1,pose);
            world[i]=parent<0?pose.Local:pose.Local*world[parent];
        }
        if(!skin)return;
        for(int i=0;i<world.Length;i++)if(!Matrix4x4.Invert(world[i],out world[i]))throw new InvalidDataException($"Singular reference bone {i}");
        doc["skins"]=new[]{new {inverseBindMatrices=Data(world,"MAT4"),joints=Enumerable.Range(1,world.Length)}};
    }
    public void Mesh(bool skinned) {
        if(Primitives.Count==0)return;
        doc["meshes"]=new[]{new {primitives=Primitives}};
        var node=nodes[Node("geometry",0)];node["mesh"]=0;
        if(skinned)node["skin"]=0;
    }
    readonly Dictionary<string,int> textureIds=new(StringComparer.OrdinalIgnoreCase);
    public int Material(string name,string? key,byte[]? jpeg,float opacity) {
        var pbr=new Dict {["metallicFactor"]=0,["roughnessFactor"]=1};
        bool alpha=jpeg is [137,80,78,71,..];
        if(key!=null && jpeg!=null) {
            if(!textureIds.TryGetValue(key,out int idx)) {
                idx=textureIds[key]=textures.Count;
                textures.Add(new {source=images.Count});
                images.Add(new {name=key,bufferView=View(jpeg),mimeType=alpha?"image/png":"image/jpeg"});
            }
            pbr["baseColorTexture"]=new {index=idx};
        } else pbr["baseColorFactor"]=new[]{.36,.335,.31,1};
        if(opacity<1)pbr["baseColorFactor"]=new[]{1f,1,1,opacity};
        materials.Add(new {name,pbrMetallicRoughness=pbr,doubleSided=true,alphaMode=opacity<1?"BLEND":alpha?"MASK":"OPAQUE"});
        return materials.Count-1;
    }
    public int Time(float[] time)=>Data(time,"SCALAR",min:[time[0]],max:[time[^1]]);
    public void Track<T>(int node,string path,int input,T[] values) where T:unmanaged {
        channels.Add(new {sampler=samplers.Count,target=new {node,path}});
        samplers.Add(new {input,output=Data(values,path=="rotation"?"VEC4":"VEC3"),interpolation="LINEAR"});
    }
    public void Save(string output,string? clip=null) {
        for(int i=0;i<nodes.Count;i++)if(children[i].Count>0)nodes[i]["children"]=children[i];
        doc["nodes"]=nodes;
        if(clip!=null)doc["animations"]=new[]{new {name=clip,channels,samplers}};
        if(materials.Count>0)doc["materials"]=materials;
        if(textures.Count>0){doc["images"]=images;doc["textures"]=textures;}
        if(bin.Length>0) {
            doc["buffers"]=new[]{new {byteLength=bin.Length}};
            doc["bufferViews"]=views;doc["accessors"]=accessors;
        }
        var json=JsonSerializer.SerializeToUtf8Bytes(doc);
        int len=(json.Length+3)&~3;
        while(bin.Length%4!=0)bin.WriteByte(0);
        using var buf=new MemoryStream();
        using var w=new BinaryWriter(buf);
        w.Write(0x46546c67);w.Write(2);w.Write(20+len+(bin.Length==0?0:8+(int)bin.Length));
        w.Write(len);w.Write(0x4E4F534A);w.Write(json);
        for(int i=json.Length;i<len;i++)w.Write((byte)32);
        if(bin.Length!=0){w.Write((int)bin.Length);w.Write(0x004E4942);bin.WriteTo(buf);}
        IO.Write(output,buf.ToArray());
    }
}
