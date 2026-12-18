// Minimal sampling value required by the maintained SoulsAssetPipeline decoder.
using System.Numerics;
namespace SoulsAssetPipeline.Animation;
public struct NewBlendableTransform { public Vector3 Translation; public Quaternion Rotation; public Vector3 Scale; public static NewBlendableTransform Identity=>new(){Translation=Vector3.Zero,Rotation=Quaternion.Identity,Scale=Vector3.One}; public static NewBlendableTransform Lerp(NewBlendableTransform a,NewBlendableTransform b,float t)=>new(){Translation=Vector3.Lerp(a.Translation,b.Translation,t),Rotation=Quaternion.Slerp(a.Rotation,b.Rotation,t),Scale=Vector3.Lerp(a.Scale,b.Scale,t)}; }
