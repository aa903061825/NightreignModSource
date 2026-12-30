using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Numerics;
using System.Security.Cryptography;
using System.Text.Json;

// Writes caller-sampled, explicitly bound transforms. It does not infer bones,
// Avatar muscles, source engine state, or gameplay consumption.
static class Program
{
    public sealed class Pin { public string Path { get; set; } = ""; public string Sha256 { get; set; } = ""; }
    public sealed class Bone { public string Name { get; set; } = ""; public int Parent { get; set; } public float[] Rest { get; set; } = []; }
    public sealed class MotionRequest
    {
        public Pin Samples { get; set; } = new();
        public Pin NativeReference { get; set; } = new();
        public Pin? Compendium { get; set; }
        public float[] ExpectedUp { get; set; } = [];
        public float[] ExpectedForward { get; set; } = [];
        public bool AllowYaw { get; set; }
    }
    public sealed class MotionSamples
    {
        public string Schema { get; set; } = "";
        public string CoordinateSpace { get; set; } = "";
        public float Duration { get; set; }
        public int Frames { get; set; }
        public List<float[]> Samples { get; set; } = [];
    }
    public sealed class Request
    {
        public string Schema { get; set; } = "";
        public Pin Registry { get; set; } = new();
        public Pin Samples { get; set; } = new();
        public Pin? Skeleton { get; set; }
        public Pin? SkeletonCompendium { get; set; }
        public string SkeletonName { get; set; } = "";
        public List<Bone>? Bones { get; set; }
        public MotionRequest? ExtractedMotion { get; set; }
        public bool NativeNamedTracks { get; set; }
        public bool EnsureQuaternionHemisphereContinuity { get; set; }
        public string Output { get; set; } = "";
        public string Diagnostic { get; set; } = "";
        public string SkeletonOutput { get; set; } = "";
        public string Report { get; set; } = "";
    }
    public sealed class Samples
    {
        public string Schema { get; set; } = "";
        public float Duration { get; set; }
        public int Frames { get; set; }
        public List<int> BoneIndices { get; set; } = [];
        public List<float[]> Transforms { get; set; } = [];
    }
    static readonly JsonSerializerOptions Json = new() { WriteIndented = true, PropertyNameCaseInsensitive = true };
    static string Hash(string p) => Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(p))).ToLowerInvariant();
    static void Need(bool ok, string text) { if (!ok) throw new InvalidDataException(text); }
    static void Check(Pin p) => Need(File.Exists(p.Path) && Hash(p.Path) == p.Sha256.ToLowerInvariant(), "Stale pinned input: " + p.Path);
    static hkQsTransform Transform(float[] v)
    {
        Need(v.Length == 10 && v.All(float.IsFinite), "Transforms require finite t3/q4/s3");
        Need(Math.Abs(v.Skip(3).Take(4).Sum(x => x * x) - 1) < 0.0002, "Nonunit quaternion");
        Need(v.Skip(7).All(x => x > 0), "Positive scales required");
        return new() { m_translation = new(v[0], v[1], v[2], 0), m_rotation = new(v[3], v[4], v[5], v[6]), m_scale = new(v[7], v[8], v[9], 0) };
    }
    static float[] Values(hkQsTransform t) => [t.m_translation.X,t.m_translation.Y,t.m_translation.Z,t.m_rotation.X,t.m_rotation.Y,t.m_rotation.Z,t.m_rotation.W,t.m_scale.X,t.m_scale.Y,t.m_scale.Z];
    static float[] Values(Vector4 t) => [t.X,t.Y,t.Z,t.W];
    sealed record QuaternionContinuityProof(bool Applied, int SignFlippedSamples,
        int InputNegativeAdjacentPairs, int OutputNegativeAdjacentPairs,
        double InputMinimumAdjacentDot, double OutputMinimumAdjacentDot,
        bool FirstFrameFloat32Exact, bool TranslationScaleFloat32Exact,
        bool QuaternionRotationMatricesExact);
    static double QuaternionDot(float[] a, float[] b) =>
        Enumerable.Range(3,4).Sum(i => (double)a[i] * b[i]);
    static double[] RotationMatrix(float[] v)
    {
        double x=v[3], y=v[4], z=v[5], w=v[6];
        return [1-2*y*y-2*z*z,2*x*y-2*z*w,2*x*z+2*y*w,
            2*x*y+2*z*w,1-2*x*x-2*z*z,2*y*z-2*x*w,
            2*x*z-2*y*w,2*y*z+2*x*w,1-2*x*x-2*y*y];
    }
    static (Samples Samples, QuaternionContinuityProof Proof) ContinuousQuaternionSamples(Samples input)
    {
        // Only quaternion representation changes: no normalization, resampling,
        // axis adjustment, rest-pose correction, or first-frame sign selection.
        foreach (var value in input.Transforms) Transform(value);
        var output = new Samples { Schema=input.Schema, Duration=input.Duration,
            Frames=input.Frames, BoneIndices=input.BoneIndices.ToList(),
            Transforms=input.Transforms.Select(value => value.ToArray()).ToList() };
        int tracks=input.BoneIndices.Count, flipped=0, negativeBefore=0, negativeAfter=0;
        double minBefore=double.PositiveInfinity, minAfter=double.PositiveInfinity;
        for (int track=0; track<tracks; track++)
            for (int frame=1; frame<input.Frames; frame++)
            {
                int index=frame*tracks+track, previous=index-tracks;
                double before=QuaternionDot(input.Transforms[previous],input.Transforms[index]);
                minBefore=Math.Min(minBefore,before); if(before<0) negativeBefore++;
                if (QuaternionDot(output.Transforms[previous],output.Transforms[index])<0)
                {
                    for (int component=3; component<7; component++)
                        output.Transforms[index][component]=-output.Transforms[index][component];
                    flipped++;
                }
                double after=QuaternionDot(output.Transforms[previous],output.Transforms[index]);
                minAfter=Math.Min(minAfter,after); if(after<0) negativeAfter++;
            }
        for (int i=0; i<input.Transforms.Count; i++)
        {
            var source=input.Transforms[i]; var target=output.Transforms[i];
            Need(Enumerable.Range(0,10).Where(k=>k<3||k>=7).All(k=>
                BitConverter.SingleToInt32Bits(source[k])==BitConverter.SingleToInt32Bits(target[k])),
                "Continuity changed translation/scale");
            Need(RotationMatrix(source).SequenceEqual(RotationMatrix(target)),
                "Continuity changed a sampled rotation matrix");
            if(i<tracks) Need(source.Select(BitConverter.SingleToInt32Bits)
                .SequenceEqual(target.Select(BitConverter.SingleToInt32Bits)),"Continuity changed first frame");
        }
        Need(negativeAfter==0,"Quaternion sign continuity failed");
        return (output,new(true,flipped,negativeBefore,negativeAfter,minBefore,minAfter,true,true,true));
    }
    static hkaDefaultAnimatedReferenceFrame LoadMotion(HavokTypeRegistry registry, MotionRequest p, Samples s)
    {
        Check(p.Samples); Check(p.NativeReference); if (p.Compendium != null) Check(p.Compendium);
        var m = JsonSerializer.Deserialize<MotionSamples>(File.ReadAllText(p.Samples.Path), Json)!;
        Need(m.Schema == "EldenNR.SampledPlanarReferenceMotion.v1" && m.CoordinateSpace == "NATIVE_ACTOR_MODEL" && m.Frames == s.Frames && m.Duration == s.Duration && m.Samples.Count == s.Frames, "Motion timing/space differs from pose");
        Need(m.Samples.All(v => v.Length == 4 && v.All(float.IsFinite) && v[1] == 0 && (p.AllowYaw || v[3] == 0)) && m.Samples[0].All(v => v == 0), "Explicit zero-origin planar XYZ/yaw samples required");
        var source = new HavokBinarySerializer(registry);
        if (p.Compendium != null) source.LoadCompendium(p.Compendium.Path);
        var native = source.ReadAllObjects(p.NativeReference.Path).OfType<hkaDefaultAnimatedReferenceFrame>().Single();
        Need(p.ExpectedUp.Length == 4 && p.ExpectedForward.Length == 4 && Values(native.m_up).SequenceEqual(p.ExpectedUp) && Values(native.m_forward).SequenceEqual(p.ExpectedForward), "Native reference basis preimage differs");
        Need(Values(native.m_up).SequenceEqual(new float[] {0,1,0,0}) && Values(native.m_forward).SequenceEqual(new float[] {0,0,1,0}), "This planar entry requires inspected native Y-up/Z-forward coordinates");
        return new() { m_up = native.m_up, m_forward = native.m_forward, m_duration = m.Duration,
            m_referenceFrameSamples = m.Samples.Select(v => new Vector4(v[0],v[1],v[2],v[3])).ToList() };
    }
    static void CompareMotion(hkaDefaultAnimatedReferenceFrame expected, hkaDefaultAnimatedReferenceFrame actual)
    {
        Need(Values(expected.m_up).SequenceEqual(Values(actual.m_up)) && Values(expected.m_forward).SequenceEqual(Values(actual.m_forward)) && expected.m_duration == actual.m_duration && expected.m_referenceFrameSamples.Count == actual.m_referenceFrameSamples.Count, "Reference motion metadata differs");
        for (int i=0;i<expected.m_referenceFrameSamples.Count;i++)
            Need(Values(expected.m_referenceFrameSamples[i]).Select(BitConverter.SingleToInt32Bits).SequenceEqual(Values(actual.m_referenceFrameSamples[i]).Select(BitConverter.SingleToInt32Bits)), "Reference sample float bits differ: " + i);
    }
    static hkRootLevelContainer Root(hkaAnimationContainer c) => new() { m_namedVariants = [new() { m_name = "Merged Animation Container", m_className = "hkaAnimationContainer", m_variant = c }] };
    static void CompareSkeleton(hkaSkeleton a, hkaSkeleton b)
    {
        Need(a.m_name == b.m_name && a.m_bones.Count == b.m_bones.Count && a.m_parentIndices.SequenceEqual(b.m_parentIndices), "Skeleton name/hierarchy differs after readback");
        for (int i = 0; i < a.m_bones.Count; i++)
            Need(a.m_bones[i].m_name == b.m_bones[i].m_name && a.m_bones[i].m_lockTranslation == b.m_bones[i].m_lockTranslation && Values(a.m_referencePose[i]).SequenceEqual(Values(b.m_referencePose[i])), "Skeleton reference/bone differs: " + i);
    }
    static void Verify(HavokTypeRegistry registry, string path, Samples s, hkaSkeleton skeleton, bool embed, hkaDefaultAnimatedReferenceFrame? motion = null, bool nativeNamedTracks = false)
    {
        var all = new HavokBinarySerializer(registry).ReadAllObjects(path).ToList();
        var container = all.OfType<hkaAnimationContainer>().Single();
        var root = all.OfType<hkRootLevelContainer>().Single();
        Need(root.m_namedVariants.Count == 1 && ReferenceEquals(root.m_namedVariants[0].m_variant, container), "Root container closure differs");
        Need(container.m_skeletons.Count == (embed ? 1 : 0) && container.m_animations.Count == 1 && container.m_bindings.Count == 1 && container.m_attachments.Count == 0 && container.m_skins.Count == 0, "Animation container closure differs");
        var animation = all.OfType<hkaInterleavedUncompressedAnimation>().Single();
        var binding = all.OfType<hkaAnimationBinding>().Single();
        Need(ReferenceEquals(binding.m_animation, animation) && ReferenceEquals(container.m_animations[0], animation) && ReferenceEquals(container.m_bindings[0], binding), "Shared binding animation differs");
        Need(animation.m_type == hkaAnimation.AnimationType.HK_INTERLEAVED_ANIMATION && animation.m_duration == s.Duration && animation.m_numberOfTransformTracks == s.BoneIndices.Count && animation.m_numberOfFloatTracks == 0 && animation.m_floats.Count == 0 && animation.m_annotationTracks.Count == (nativeNamedTracks ? s.BoneIndices.Count : 0), "Animation metadata differs");
        if (nativeNamedTracks)
            for (int i = 0; i < s.BoneIndices.Count; i++)
                Need(animation.m_annotationTracks[i].m_trackName == skeleton.m_bones[s.BoneIndices[i]].m_name && animation.m_annotationTracks[i].m_annotations.Count == 0, "Native track name or empty annotations differ: " + i);
        if (motion == null) Need(animation.m_extractedMotion == null && !all.OfType<hkaDefaultAnimatedReferenceFrame>().Any(), "Unexpected extracted motion");
        else {
            var reference = all.OfType<hkaDefaultAnimatedReferenceFrame>().Single();
            Need(ReferenceEquals(animation.m_extractedMotion, reference), "Reference motion not reachable from animation");
            CompareMotion(motion, reference);
        }
        Need(binding.m_originalSkeletonName == skeleton.m_name && binding.m_transformTrackToBoneIndices.Select(x => (int)x).SequenceEqual(s.BoneIndices) && binding.m_floatTrackToFloatSlotIndices.Count == 0 && binding.m_partitionIndices.Count == 0 && binding.m_blendHint == hkaAnimationBinding.BlendHint.NORMAL, "Binding differs");
        Need(animation.m_transforms.Count == s.Transforms.Count, "Transform sample count differs");
        for (int i = 0; i < s.Transforms.Count; i++) Need(Values(animation.m_transforms[i]).Select(BitConverter.SingleToInt32Bits).SequenceEqual(s.Transforms[i].Select(BitConverter.SingleToInt32Bits)), "Transform sample float bits differ: " + i);
        if (embed) CompareSkeleton(skeleton, all.OfType<hkaSkeleton>().Single());
        else Need(!all.OfType<hkaSkeleton>().Any(), "Gameplay clip embeds a skeleton");
    }
    public static int Main(string[] args)
    {
        try
        {
            Need(args.Length == 1, "Usage: UnityAnimationImport.exe request.json");
            var p = JsonSerializer.Deserialize<Request>(File.ReadAllText(args[0]), Json)!;
            Need(p.Schema == "EldenNR.SampledAnimationImport.v1", "Unknown schema");
            Check(p.Registry); Check(p.Samples); if (p.Skeleton != null) Check(p.Skeleton);
            Need((p.Skeleton != null) != (p.Bones != null), "Choose exactly one pinned skeleton or explicit bones");
            var s = JsonSerializer.Deserialize<Samples>(File.ReadAllText(p.Samples.Path), Json)!;
            Need(s.Schema == "EldenNR.SampledTransforms.v1" && s.Frames >= 2 && float.IsFinite(s.Duration) && s.Duration > 0 && s.Duration <= 30, "Invalid sample timing");
            Need(s.BoneIndices.Count > 0 && s.BoneIndices.Distinct().Count() == s.BoneIndices.Count && s.Transforms.Count == s.Frames * s.BoneIndices.Count, "Invalid sample binding/count");
            var registry = HavokTypeRegistry.Load(p.Registry.Path);
            hkaSkeleton skeleton;
            if (p.Skeleton != null)
            {
                var skeletonReader = new HavokBinarySerializer(registry);
                if (p.SkeletonCompendium != null) { Check(p.SkeletonCompendium); skeletonReader.LoadCompendium(p.SkeletonCompendium.Path); }
                skeleton = skeletonReader.ReadAllObjects(p.Skeleton.Path).OfType<hkaSkeleton>().Single();
            }
            else
            {
                var bones = p.Bones!;
                Need(bones.Count > 0 && bones.Count <= short.MaxValue && bones.Select(x => x.Name).Distinct().Count() == bones.Count && bones.All(x => !string.IsNullOrEmpty(x.Name)) && !string.IsNullOrEmpty(p.SkeletonName), "Invalid explicit skeleton");
                for (int i = 0; i < bones.Count; i++) Need(bones[i].Parent >= -1 && bones[i].Parent < i, "Unordered/cyclic explicit skeleton");
                skeleton = new() { m_name = p.SkeletonName, m_parentIndices = bones.Select(x => checked((short)x.Parent)).ToList(), m_bones = bones.Select(x => new hkaBone { m_name = x.Name, m_lockTranslation = false }).ToList(), m_referencePose = bones.Select(x => Transform(x.Rest)).ToList() };
            }
            Need(s.BoneIndices.All(i => i >= 0 && i < skeleton.m_bones.Count), "Binding out of skeleton range");
            QuaternionContinuityProof? continuity=null;
            if (p.EnsureQuaternionHemisphereContinuity)
            {
                var canonical=ContinuousQuaternionSamples(s);
                s=canonical.Samples; continuity=canonical.Proof;
            }
            var motion = p.ExtractedMotion == null ? null : LoadMotion(registry, p.ExtractedMotion, s);
            var animation = new hkaInterleavedUncompressedAnimation { m_type = hkaAnimation.AnimationType.HK_INTERLEAVED_ANIMATION, m_duration = s.Duration, m_numberOfTransformTracks = s.BoneIndices.Count, m_transforms = s.Transforms.Select(Transform).ToList(), m_extractedMotion = motion };
            if (p.NativeNamedTracks)
            {
                var names = s.BoneIndices.Select(i => skeleton.m_bones[i].m_name).ToArray();
                Need(names.All(n => !string.IsNullOrEmpty(n)) && names.Distinct().Count() == names.Length, "Native named tracks require unique nonempty bound bone names");
                animation.m_annotationTracks = names.Select(n => new hkaAnnotationTrack { m_trackName = n, m_annotations = [] }).ToList();
            }
            var binding = new hkaAnimationBinding { m_originalSkeletonName = skeleton.m_name, m_animation = animation, m_transformTrackToBoneIndices = s.BoneIndices.Select(i => checked((short)i)).ToList(), m_blendHint = hkaAnimationBinding.BlendHint.NORMAL };
            var container = new hkaAnimationContainer { m_animations = [animation], m_bindings = [binding] };
            var outputs = new[] { p.Output, p.Diagnostic, p.SkeletonOutput, p.Report }.Where(x => x.Length > 0).Select(Path.GetFullPath).ToArray();
            Need(outputs.Distinct(StringComparer.OrdinalIgnoreCase).Count() == outputs.Length && outputs.All(x => !File.Exists(x) && !File.Exists(x + ".pending")), "Fresh distinct outputs required");
            var inputs = new List<Pin> { p.Registry, p.Samples };
            if (p.Skeleton != null) inputs.Add(p.Skeleton);
            if (p.ExtractedMotion != null) { inputs.Add(p.ExtractedMotion.Samples); inputs.Add(p.ExtractedMotion.NativeReference); if(p.ExtractedMotion.Compendium != null) inputs.Add(p.ExtractedMotion.Compendium); }
            Need(!outputs.Any(x => inputs.Any(i => Path.GetFullPath(i.Path).Equals(x, StringComparison.OrdinalIgnoreCase))), "Output overlaps an input");
            foreach (var x in outputs) Directory.CreateDirectory(Path.GetDirectoryName(x)!);
            var ser = new HavokBinarySerializer(registry);
            ser.Write(Root(container), p.Output + ".pending"); Verify(registry, p.Output + ".pending", s, skeleton, false, motion, p.NativeNamedTracks);
            if (p.Diagnostic.Length > 0) { container.m_skeletons = [skeleton]; ser.Write(Root(container), p.Diagnostic + ".pending"); Verify(registry, p.Diagnostic + ".pending", s, skeleton, true, motion, p.NativeNamedTracks); }
            if (p.SkeletonOutput.Length > 0)
            {
                ser.Write(Root(new() { m_skeletons = [skeleton] }), p.SkeletonOutput + ".pending");
                var actual = new HavokBinarySerializer(registry).ReadAllObjects(p.SkeletonOutput + ".pending").OfType<hkaSkeleton>().Single(); CompareSkeleton(skeleton, actual);
            }
            foreach (var input in inputs) Check(input);
            File.Move(p.Output + ".pending", p.Output);
            if (p.Diagnostic.Length > 0) File.Move(p.Diagnostic + ".pending", p.Diagnostic);
            if (p.SkeletonOutput.Length > 0) File.Move(p.SkeletonOutput + ".pending", p.SkeletonOutput);
            File.WriteAllText(p.Report, JsonSerializer.Serialize(new { status = "SAMPLED_ANIMATION_TYPED_READBACK_PASS", frames = s.Frames, tracks = s.BoneIndices.Count, duration = s.Duration, skeleton = skeleton.m_name, skeletonBones = skeleton.m_bones.Count, output = p.Output, outputSha256 = Hash(p.Output), samplesSha256 = p.Samples.Sha256, completeTransformFloat32ReadbackExact = true, sourceTransformFloat32Exact = continuity == null || continuity.SignFlippedSamples == 0, quaternionContinuity = continuity, skeletonIncludedInGameplayClip = false, hasExtractedMotion = motion != null, motionFrames = motion?.m_referenceFrameSamples.Count, nativeMotionBasisSourceSha256 = p.ExtractedMotion?.NativeReference.Sha256, motionSamplesSha256 = p.ExtractedMotion?.Samples.Sha256, completeMotionFloat32ReadbackExact = motion != null, gameplay = "NOT_RUN" }, Json));
            Console.WriteLine($"SAMPLED_ANIMATION_TYPED_READBACK_PASS frames={s.Frames} tracks={s.BoneIndices.Count}");
            return 0;
        }
        catch (Exception e) { Console.Error.WriteLine(e); return 1; }
    }
}
