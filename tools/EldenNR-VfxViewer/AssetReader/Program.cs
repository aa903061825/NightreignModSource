using System.Numerics;
using System.Security.Cryptography;
using System.Text.Json;
using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using SoulsAssetPipeline.Animation;

// Read-only real HKX -> sampled local transforms. Spline decompression comes
// from the project's maintained SoulsAssetPipeline, not a generated motion.
try {
if(args.Length == 3 && args[0] == "--vertex-inputs") return VertexInputs.Run(args[1], args[2]);
if(args.Length == 5 && args[0] == "--pose-evidence") return PoseEvidence.Run(args[1], args[2], args[3], args[4]);
if(args.Length != 5) throw new ArgumentException("AssetReader registry skeleton animation compendium output.json");
if(File.Exists(args[4]))throw new InvalidDataException("A fresh output is required; existing/source files are never overwritten");
string InputHash(string p)=>Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(p))).ToLowerInvariant();
var inputPaths=args.Take(4).Where(p=>p!="-").ToArray();
var inputHashes=inputPaths.Select(InputHash).ToArray();
var registry=HavokTypeRegistry.Load(args[0]);
var skeletonSerializer=new HavokBinarySerializer(registry); if(args[3]!="-")skeletonSerializer.LoadCompendium(args[3]);
using var skStream=File.OpenRead(args[1]);
var skeleton=skeletonSerializer.ReadAllObjects(skStream).OfType<hkaSkeleton>().Single();
var serializer=new HavokBinarySerializer(registry); if(args[3]!="-")serializer.LoadCompendium(args[3]);
using var animStream=File.OpenRead(args[2]);
var objects=serializer.ReadAllObjects(animStream).ToList();
var animation=objects.OfType<hkaAnimation>().Single();
var spline=animation as hkaSplineCompressedAnimation;
var interleaved=animation as hkaInterleavedUncompressedAnimation;
var binding=objects.OfType<hkaAnimationBinding>().Single();
if((spline is null && interleaved is null) || spline?.m_endian is not (null or 0) || binding.m_blendHint!=0 || animation.m_numberOfFloatTracks!=0) throw new InvalidDataException("Only normal spline/interleaved transform animation is supported");
if(animation.m_numberOfTransformTracks<=0)throw new InvalidDataException("Empty transform animation");
if(interleaved is not null && interleaved.m_transforms.Count%animation.m_numberOfTransformTracks!=0)throw new InvalidDataException("Interleaved frame extent mismatch");
int numFrames=spline?.m_numFrames??interleaved!.m_transforms.Count/animation.m_numberOfTransformTracks;
float frameDuration=spline?.m_frameDuration??(numFrames>1?animation.m_duration/(numFrames-1):0);
if(numFrames<2 || !float.IsFinite(frameDuration) || frameDuration<=0)throw new InvalidDataException("Invalid animation frame timing");
if(animation.m_extractedMotion is not null and not hkaDefaultAnimatedReferenceFrame)
 throw new InvalidDataException("Unsupported native extracted-motion class: "+animation.m_extractedMotion.GetType().FullName);
var blocks=spline is null?null:SplineCompressedAnimation.ReadSplineCompressedAnimByteBlock(false,spline.m_data.ToArray(),animation.m_numberOfTransformTracks,spline.m_numBlocks);
var frames=new List<float[][]>();
float[] RawVector4(Vector4 v){var result=new[]{v.X,v.Y,v.Z,v.W};if(result.Any(x=>!float.IsFinite(x)))throw new InvalidDataException("Nonfinite extracted-motion vector");return result;}
var referenceFrame=animation.m_extractedMotion as hkaDefaultAnimatedReferenceFrame;
if(referenceFrame is not null && (!float.IsFinite(referenceFrame.m_duration)||referenceFrame.m_duration<0))throw new InvalidDataException("Invalid extracted-motion duration");
var rootMotion=referenceFrame is null?null:new{
 type=referenceFrame.GetType().Name,duration=referenceFrame.m_duration,
 up=RawVector4(referenceFrame.m_up),forward=RawVector4(referenceFrame.m_forward),
 sampleLayout="Raw source Vector4 XYZW; maintained pipeline interprets XYZ as translation and W as Y-axis yaw radians",
 sourceAnimationSha256=inputHashes[2],samples=referenceFrame.m_referenceFrameSamples.Select(RawVector4).ToArray()
};
float[] Pose(Vector3 p,Quaternion q,Vector3 s){q=Quaternion.Normalize(q);var result=new[]{p.X,p.Y,p.Z,q.X,q.Y,q.Z,q.W,s.X,s.Y,s.Z};if(result.Any(x=>!float.IsFinite(x)))throw new InvalidDataException("Nonfinite pose");return result;}
for(int frame=0;frame<numFrames;frame++){
 var local=skeleton.m_referencePose.Select(p=>Pose(new(p.m_translation.X,p.m_translation.Y,p.m_translation.Z),p.m_rotation,new(p.m_scale.X,p.m_scale.Y,p.m_scale.Z))).ToArray();
 int block=spline is null?0:Math.Min(spline.m_numBlocks-1,frame/(spline.m_maxFramesPerBlock-1));
 float at=spline is null?0:frame-block*(spline.m_maxFramesPerBlock-1);
 for(int ti=0;ti<animation.m_numberOfTransformTracks;ti++){
  int bone=binding.m_transformTrackToBoneIndices.Count>0?binding.m_transformTrackToBoneIndices[ti]:ti;
  if(bone<0)continue;if(bone>=local.Length)throw new InvalidDataException("Track binding outside skeleton");
  if(interleaved is not null){var ip=interleaved.m_transforms[frame*animation.m_numberOfTransformTracks+ti];local[bone]=Pose(new(ip.m_translation.X,ip.m_translation.Y,ip.m_translation.Z),ip.m_rotation,new(ip.m_scale.X,ip.m_scale.Y,ip.m_scale.Z));continue;}
  var t=blocks![block][ti];var p=skeleton.m_referencePose[bone];
  Vector3 refP=new(p.m_translation.X,p.m_translation.Y,p.m_translation.Z),refS=new(p.m_scale.X,p.m_scale.Y,p.m_scale.Z);
  float Part(SplineCompressedAnimation.SplineTrackVector3? curve,Vector3 value,List<SplineCompressedAnimation.FlagOffset> mask,Vector3 fallback,int component){
   if(curve!=null)return (component==0?curve.GetValueX(at):component==1?curve.GetValueY(at):curve.GetValueZ(at)) ?? (component==0?fallback.X:component==1?fallback.Y:fallback.Z);
   var flag=component==0?SplineCompressedAnimation.FlagOffset.StaticX:component==1?SplineCompressedAnimation.FlagOffset.StaticY:SplineCompressedAnimation.FlagOffset.StaticZ;
   return mask.Contains(flag)?(component==0?value.X:component==1?value.Y:value.Z):(component==0?fallback.X:component==1?fallback.Y:fallback.Z);
  }
  var pos=new Vector3(Part(t.SplinePosition,t.StaticPosition,t.Mask.PositionTypes,refP,0),Part(t.SplinePosition,t.StaticPosition,t.Mask.PositionTypes,refP,1),Part(t.SplinePosition,t.StaticPosition,t.Mask.PositionTypes,refP,2));
  var scale=new Vector3(Part(t.SplineScale,t.StaticScale,t.Mask.ScaleTypes,refS,0),Part(t.SplineScale,t.StaticScale,t.Mask.ScaleTypes,refS,1),Part(t.SplineScale,t.StaticScale,t.Mask.ScaleTypes,refS,2));
  var rot=t.SplineRotation!=null?t.SplineRotation.GetValue(at):t.HasStaticRotation?t.StaticRotation:p.m_rotation;
  local[bone]=Pose(pos,rot,scale);
 }
 frames.Add(local);
}
string Hash(string p)=>Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(p))).ToLowerInvariant();
var result=new{schema="EldenNR.NativeAnimationSamples.v1",source=new{animation=Path.GetFullPath(args[2]),animationSha256=Hash(args[2]),skeleton=Path.GetFullPath(args[1]),skeletonSha256=Hash(args[1]),compendium=args[3]=="-"?null:Path.GetFullPath(args[3]),compendiumSha256=args[3]=="-"?null:Hash(args[3]),animationType=animation.GetType().Name},name=skeleton.m_name,names=skeleton.m_bones.Select(x=>x.m_name),parents=skeleton.m_parentIndices,duration=animation.m_duration,frameDuration,numFrames,frameLayout="translation XYZ; quaternion XYZW; scale XYZ; native Y-up",referencePoses=skeleton.m_referencePose.Select(p=>Pose(new(p.m_translation.X,p.m_translation.Y,p.m_translation.Z),p.m_rotation,new(p.m_scale.X,p.m_scale.Y,p.m_scale.Z))),frames,rootMotion};
var json=JsonSerializer.Serialize(result);File.WriteAllText(args[4],json);
using var read=JsonDocument.Parse(File.ReadAllText(args[4]));if(read.RootElement.GetProperty("frames").GetArrayLength()!=frames.Count)throw new InvalidDataException("Frame readback failed");
if(rootMotion is not null && read.RootElement.GetProperty("rootMotion").GetProperty("samples").GetArrayLength()!=rootMotion.samples.Length)throw new InvalidDataException("Extracted-motion readback failed");
if(inputPaths.Select(InputHash).Where((h,i)=>h!=inputHashes[i]).Any())throw new InvalidDataException("Input changed during sampling");
Console.WriteLine($"ANIMATION_SAMPLED|Frames={frames.Count}|Bones={skeleton.m_bones.Count}|Tracks={animation.m_numberOfTransformTracks}|Duration={animation.m_duration}|RootMotionSamples={rootMotion?.samples.Length??0}");
return 0;
}catch(Exception e){Console.Error.WriteLine("NATIVE_ANIMATION_REJECTED|"+e.Message);return 1;}
