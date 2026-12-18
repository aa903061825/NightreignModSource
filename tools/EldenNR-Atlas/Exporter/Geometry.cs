using System.Numerics;
using HKLib.hk2018;
using SoulsFormats;

record ModelMeta(string signature,string[] inputs,int vertices,int triangles,int textured,int primitives,float[] min,float[] max,object[] dummies,bool emptySource=false);

sealed class Geometry(Files fs) {
    readonly Textures tex=new(fs);
    public ModelMeta Export(string path,string source,string? chr,string? texRef=null,ulong? mask=null) {
        string? ani=chr==null?null:$"chr/{chr}.anibnd.dcx";
        var inputs=new HashSet<string>(Textures.Materials){source};
        if(ani!=null)inputs.Add(ani);
        string Version(IEnumerable<string> deps,bool empty) {
            bool cutout=chr=="c7500"||deps.Any(p=>p.Contains("/aet005_080")||p.Contains("/aet005_087"));
            return "geometry-1/"+source+"/"+texRef+(chr==null?"/mat-uv2":mask.HasValue?"/mask"+(empty?0:mask):"")+(cutout?"/cutout":"");
        }
        string meta=path+".meta.json";
        if(File.Exists(meta)&&File.Exists(path)){
            var cache=System.Text.Json.JsonSerializer.Deserialize<ModelMeta>(File.ReadAllBytes(meta))!;
            if(cache.signature==fs.Signature(cache.inputs,Version(cache.inputs,cache.emptySource)))return cache;
        }
        IO.Progress(0,1,"FLVER "+source);
        var bnd=fs.Bnd(source);
        tex.Register(bnd);
        var flvers=bnd.Where(f=>f.Name.EndsWith(".flver",StringComparison.OrdinalIgnoreCase)).OrderBy(f=>f.Name.Length).ToList();
        if(flvers.Count==0)throw new InvalidDataException($"No FLVER: {source}");
        var model=FLVER2.Read(flvers[0].Bytes);
        hkaSkeleton? sk=ani!=null&&fs.Exists(ani)?Havok.Skeleton(fs.Bnd(ani)):null;
        if(chr!=null) {
            foreach(string id in new[]{chr,texRef}.OfType<string>().Distinct())
                foreach(var p in Textures.Bundles(fs,id)) {
                    inputs.Add(p);
                    if(fs.Exists(p))tex.Register(fs.Bnd(p));
                }
        }
        var glb=new Glb();
        var bones=new Dictionary<string,int>();
        if(sk!=null) {
            for(int i=0;i<sk.m_bones.Count;i++)bones.TryAdd(sk.m_bones[i].m_name!,i);
            glb.Rig(sk,model.Meshes.Count>0);
        }
        var matrices=new Matrix4x4[model.Nodes.Count];
        var joints=new ushort[model.Nodes.Count];
        for(int i=0;i<model.Nodes.Count;i++){
            var mat=Matrix4x4.Identity;int joint=-1;
            for(int j=i;j>=0;j=model.Nodes[j].ParentIndex) {
                mat*=model.Nodes[j].ComputeLocalTransform();
                if(joint<0&&bones.TryGetValue(model.Nodes[j].Name,out int h))joint=h;
            }
            matrices[i]=mat;joints[i]=(ushort)Math.Max(0,joint);
        }
        string Bone(int n)=>n<0||n>=model.Nodes.Count?"":model.Nodes[n].Name;
        object[] dummies=model.Dummies.Select(d=>(object)new {refId=d.ReferenceID,parentBone=Bone(d.ParentBoneIndex),attachBone=Bone(d.AttachBoneIndex),position=Pose.V(Pose.Flip(d.Position)),forward=Pose.V(Pose.Flip(d.Forward))}).ToArray();
        int triangles=0,vertices=0,textured=0;
        var min=new Vector3(float.MaxValue);var max=-min;
        var used=new Dictionary<int,(int mat,bool hasTex,Vector2 tile)>();
        foreach(var mesh in model.Meshes) {
            var matName=model.Materials[mesh.MaterialIndex].Name;
            if(mask is ulong flags && matName.StartsWith('#')&&int.TryParse(matName.Split('#')[1],out int bit)
                &&bit is >=0 and <32&&(flags&(1UL<<bit))==0)continue;
            // Choose one non-motion-blur LOD per mesh and compact its vertex buffer.
            var set=mesh.FaceSets.Where(f=>(f.Flags&FLVER2.FaceSet.FSFlags.MotionBlur)==0&&f.Indices.Count>0)
                .OrderBy(f=>f.Flags==FLVER2.FaceSet.FSFlags.LodLevel1?0:f.Flags==0?1:2).FirstOrDefault();
            if(set==null)continue;
            var idx=set.Triangulate(mesh.Vertices.Count<65535);
            if(idx.Count==0)continue;
            var remap=new Dictionary<int,int>();
            var indices=new uint[idx.Count];
            for(int i=0;i<idx.Count;i++) {
                if(!remap.TryGetValue(idx[i],out var n))remap.Add(idx[i],n=remap.Count);
                indices[i]=(uint)n;
            }
            int count=remap.Count;
            var pos=new Vector3[count];var norm=new Vector3[count];var uv=new Vector2[count];
            var joint=new ushort[sk==null?0:count*4];var weight=new Vector4[sk==null?0:count];
            Vector3 lo=new(float.MaxValue),hi=-lo;
            int Resolve(int bone)=>mesh.BoneIndices.Count>bone&&bone>=0?mesh.BoneIndices[bone]:bone;
            foreach(var (src,n) in remap) {
                var v=mesh.Vertices[src];
                var p=v.Position;var normal=v.Normal;
                int rigid=Resolve(v.NormalW);
                if(rigid<0||rigid>=joints.Length)rigid=mesh.NodeIndex;
                if(!mesh.UseBoneWeights&&rigid>=0&&rigid<matrices.Length) {
                    p=Vector3.Transform(p,matrices[rigid]);normal=Vector3.TransformNormal(normal,matrices[rigid]);
                }
                if(sk!=null) {
                    Vector4 wt=default;
                    if(mesh.UseBoneWeights)for(int k=0;k<4;k++){
                        int b=Resolve(v.BoneIndices[k]);
                        if(b<0||b>=joints.Length||v.BoneWeights[k]<=0)continue;
                        joint[4*n+k]=joints[b];wt[k]=v.BoneWeights[k];
                    }
                    float sum=wt.X+wt.Y+wt.Z+wt.W;
                    if(sum>0)weight[n]=wt/sum;
                    else {joint[4*n]=rigid>=0&&rigid<joints.Length?joints[rigid]:(ushort)0;weight[n]=Vector4.UnitX;}
                }
                pos[n]=Pose.Flip(p);
                norm[n]=normal.LengthSquared()>1e-10f?Vector3.Normalize(Pose.Flip(normal)):Vector3.UnitY;
                if(v.UVs.Count>0)uv[n]=new(v.UVs[0].X,v.UVs[0].Y);
                lo=Vector3.Min(lo,pos[n]);hi=Vector3.Max(hi,pos[n]);
            }
            double orientation=0;
            for(int i=0;i<idx.Count;i+=3) {
                uint a=indices[i],b=indices[i+1],c=indices[i+2];
                orientation+=Vector3.Dot(Vector3.Cross(pos[b]-pos[a],pos[c]-pos[a]),norm[a]+norm[b]+norm[c]);
            }
            if(orientation<0)for(int i=0;i<idx.Count;i+=3)(indices[i+1],indices[i+2])=(indices[i+2],indices[i+1]);
            min=Vector3.Min(min,lo);max=Vector3.Max(max,hi);triangles+=indices.Length/3;vertices+=count;
            if(!used.TryGetValue(mesh.MaterialIndex,out var material)) {
                var m=model.Materials[mesh.MaterialIndex];
                string? key=tex.Albedo(m,out var tile,out var opacity);
                var jpeg=key==null?null:tex.Resolve(key,inputs);
                material=used[mesh.MaterialIndex]=(glb.Material(m.Name,key,jpeg,opacity),jpeg!=null,tile);
            }
            if(material.hasTex)textured++;
            if(chr==null && material.tile!=Vector2.One)for(int i=0;i<uv.Length;i++)uv[i]*=material.tile;
            var attributes=new Dictionary<string,int>{
                ["POSITION"]=glb.Data(pos,"VEC3",min:Pose.V(lo),max:Pose.V(hi)),
                ["NORMAL"]=glb.Data(norm,"VEC3"),["TEXCOORD_0"]=glb.Data(uv,"VEC2")
            };
            if(sk!=null){attributes["JOINTS_0"]=glb.Data(joint,"VEC4",5123,4);attributes["WEIGHTS_0"]=glb.Data(weight,"VEC4");}
            int index=count<65535?glb.Data(Array.ConvertAll(indices,x=>(ushort)x),"SCALAR",5123):glb.Data(indices,"SCALAR",5125);
            glb.Primitives.Add(new {attributes,indices=index,material=material.mat});
        }
        glb.Mesh(sk!=null);glb.Save(path);
        if(vertices==0)min=max=Vector3.Zero;
        var result=new ModelMeta(fs.Signature(inputs,Version(inputs,model.Meshes.Count==0)),inputs.ToArray(),vertices,triangles,textured,glb.Primitives.Count,Pose.V(min),Pose.V(max),dummies,model.Meshes.Count==0);
        IO.Save(meta,result);
        return result;
    }
}
