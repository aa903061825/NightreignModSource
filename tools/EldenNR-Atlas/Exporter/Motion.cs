using System.Numerics;
using HKLib.hk2018;
using Spline=SoulsAssetPipeline.Animation.SplineCompressedAnimation;
using static Pose;

// Sampling follows EldenNR-VfxViewer/AssetReader. Keep extracted motion out of Master.
static class Motion {
    public static void Write(string output,string id,object[] objects,hkaSkeleton source,hkaSkeleton target) {
        var anim=objects.OfType<hkaAnimation>().Single();
        var binding=objects.OfType<hkaAnimationBinding>().Single();
        var sp=anim as hkaSplineCompressedAnimation;
        var raw=anim as hkaInterleavedUncompressedAnimation;
        int tracks=anim.m_numberOfTransformTracks;
        if(tracks<=0||(sp==null&&raw==null)||sp?.m_endian is not (null or 0))
            throw new InvalidDataException("Unsupported HKX "+anim.GetType().Name);
        int count=sp?.m_numFrames??raw!.m_transforms.Count/tracks;
        float step=sp?.m_frameDuration??anim.m_duration/Math.Max(1,count-1);
        var blocks=sp==null?null:Spline.ReadSplineCompressedAnimByteBlock(false,sp.m_data.ToArray(),tracks,sp.m_numBlocks);
        var glb=new Glb();glb.Rig(target,false);
        int input=glb.Time(Enumerable.Range(0,count).Select(i=>i*step).ToArray());
        var targetIndices=target.m_bones.Select((b,i)=>(b,i)).ToDictionary(x=>x.b.m_name!,x=>x.i);
        var constantTime=new Lazy<int>(()=>glb.Time([0]));
        for(int t=0;t<tracks;t++) {
            int bone=binding.m_transformTrackToBoneIndices.Count==0?t:binding.m_transformTrackToBoneIndices[t];
            if(bone<0)continue;
            if(!targetIndices.TryGetValue(source.m_bones[bone].m_name!,out var to))continue;
            var reference=source.m_referencePose[bone];
            var bind=From(reference);
            var dest=From(target.m_referencePose[to]);
            var positions=new Vector3[count];var rotations=new Quaternion[count];var scales=new Vector3[count];
            for(int i=0;i<count;i++) {
                Pose pose;
                if(raw!=null)pose=From(raw.m_transforms[i*tracks+t]);
                else {
                    int block=Math.Min(sp!.m_numBlocks-1,i/(sp.m_maxFramesPerBlock-1));
                    float at=i-block*(sp.m_maxFramesPerBlock-1);
                    var track=blocks![block][t];
                    Vector3 Sample(Spline.SplineTrackVector3? curve,Vector3 val,List<Spline.FlagOffset> mask,Vector4 fallback) {
                        if(curve!=null)return new(curve.GetValueX(at)??fallback.X,curve.GetValueY(at)??fallback.Y,curve.GetValueZ(at)??fallback.Z);
                        return new(mask.Contains(Spline.FlagOffset.StaticX)?val.X:fallback.X,
                            mask.Contains(Spline.FlagOffset.StaticY)?val.Y:fallback.Y,mask.Contains(Spline.FlagOffset.StaticZ)?val.Z:fallback.Z);
                    }
                    var p=Sample(track.SplinePosition,track.StaticPosition,track.Mask.PositionTypes,reference.m_translation);
                    var s=Sample(track.SplineScale,track.StaticScale,track.Mask.ScaleTypes,reference.m_scale);
                    var q=track.SplineRotation?.GetValue(at)??(track.HasStaticRotation?track.StaticRotation:reference.m_rotation);
                    pose=new(Flip(p),Flip(q),s);
                }
                if(binding.m_blendHint!=0) {
                    pose=new(dest.P+pose.P,Quaternion.Normalize(binding.m_blendHint==hkaAnimationBinding.BlendHint.ADDITIVE_PARENT_SPACE?
                        pose.Q*dest.Q:dest.Q*pose.Q),dest.S*pose.S);
                } else if(source!=target && bind!=dest) {
                    pose=new(dest.P+(pose.P-bind.P),Quaternion.Normalize(pose.Q*Quaternion.Inverse(bind.Q)*dest.Q),pose.S);
                }
                if(!float.IsFinite(pose.P.LengthSquared()+pose.S.LengthSquared()+pose.Q.LengthSquared()))throw new InvalidDataException($"Nonfinite {id}, bone {bone}, sample {i}");
                positions[i]=pose.P;scales[i]=pose.S;
                rotations[i]=i>0&&Quaternion.Dot(rotations[i-1],pose.Q)<0?-pose.Q:pose.Q;
            }
            void Emit<T>(string name,T[] samples,T rest) where T:unmanaged,IEquatable<T> {
                if(samples.All(x=>x.Equals(samples[0]))) {
                    if(!samples[0].Equals(rest))glb.Track<T>(to+1,name,constantTime.Value,[samples[0]]);
                } else glb.Track(to+1,name,input,samples);
            }
            Emit("translation",positions,dest.P);Emit("rotation",rotations,dest.Q);Emit("scale",scales,dest.S);
        }
        if(anim.m_extractedMotion is not (null or hkaDefaultAnimatedReferenceFrame))throw new InvalidDataException("Unsupported extracted motion");
        var rm=anim.m_extractedMotion as hkaDefaultAnimatedReferenceFrame;
        if(rm!=null&&rm.m_referenceFrameSamples.Count>0) {
            var samples=rm.m_referenceFrameSamples;
            int times=glb.Time(Enumerable.Range(0,samples.Count).Select(i=>i*rm.m_duration/Math.Max(1,samples.Count-1)).ToArray());
            glb.Track(0,"translation",times,samples.Select(s=>new Vector3(-s.X,s.Y,s.Z)).ToArray());
            glb.Track(0,"rotation",times,samples.Select(s=>Quaternion.CreateFromAxisAngle(Vector3.UnitY,-s.W)).ToArray());
        } else glb.Track(0,"translation",input,new Vector3[count]);
        glb.Save(output,id);
    }
}
