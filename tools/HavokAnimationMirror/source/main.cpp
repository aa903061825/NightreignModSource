// Minimal Havok 2018 animation mirror tool.

#include <Common/Base/hkBase.h>
#include <Common/Base/Memory/System/Util/hkMemoryInitUtil.h>
#include <Common/Base/Memory/Allocator/Malloc/hkMallocAllocator.h>
#include <Common/Base/System/Error/hkErrorReport.cxx>
#include <Common/Base/System/Init/PlatformInit.h>
#include <Common/Base/System/Main/hkMain.cxx>
#include <Common/Base/Serialize/hkSerialize.h>
#include <Common/Base/Serialize/Resource/hkResource.h>
#include <Common/Base/Serialize/Format/Tagfile/hkTagfileWriteFormat.h>
#include <Common/GeometryUtilities/Skeleton/hkaSkeleton.h>
#include <Common/Serialize/Util/hkRootLevelContainer.h>
#include <Animation/Animation/hkaAnimationContainer.h>
#include <Animation/Animation/Animation/hkaAnimation.h>
#include <Animation/Animation/Animation/hkaAnimationBinding.h>
#include <Animation/Animation/Animation/Interleaved/hkaInterleavedUncompressedAnimation.h>
#include <Animation/Animation/Animation/Mirrored/hkaMirroredAnimation.h>
#include <Animation/Animation/Animation/Mirrored/hkaMirroredSkeleton.h>

#include <stdio.h>
#include <string.h>

struct Options
{
    const char* skeletonPath;
    const char* compendiumPath;
    const char* inputPath;
    const char* outputPath;
    const char* axis;
    const char* rootMode;
    const char* invariantMode;
    bool pc64;
    bool sdkMirror;
};

static void usage()
{
    printf("Usage: AnimationMirror --skeleton <skeleton.hkx> [--compendium <types.compendium>] [--axis x|y|z] [--root-mode none|translation|rotation|full] [--invariants reference|fixed] [--pc64] <input.hkx> <output.hkx>\n");
}

static bool parseOptions(int argc, const char** argv, Options& options)
{
    options.skeletonPath = HK_NULL;
    options.compendiumPath = HK_NULL;
    options.inputPath = HK_NULL;
    options.outputPath = HK_NULL;
    options.axis = "x";
    options.rootMode = "translation";
    options.invariantMode = "reference";
    options.pc64 = false;
    options.sdkMirror = false;

    for (int i = 0; i < argc; ++i)
    {
        if (hkString::strCmp(argv[i], "--skeleton") == 0)
        {
            if (++i >= argc) return false;
            options.skeletonPath = argv[i];
        }
        else if (hkString::strCmp(argv[i], "--compendium") == 0)
        {
            if (++i >= argc) return false;
            options.compendiumPath = argv[i];
        }
        else if (hkString::strCmp(argv[i], "--axis") == 0)
        {
            if (++i >= argc) return false;
            options.axis = argv[i];
        }
        else if (hkString::strCmp(argv[i], "--root-mode") == 0)
        {
            if (++i >= argc) return false;
            options.rootMode = argv[i];
        }
        else if (hkString::strCmp(argv[i], "--invariants") == 0)
        {
            if (++i >= argc) return false;
            options.invariantMode = argv[i];
        }
        else if (hkString::strCmp(argv[i], "--pc64") == 0)
        {
            options.pc64 = true;
        }
        else if (hkString::strCmp(argv[i], "--sdk-mirror") == 0)
        {
            options.sdkMirror = true;
        }
        else if (!options.inputPath)
        {
            options.inputPath = argv[i];
        }
        else if (!options.outputPath)
        {
            options.outputPath = argv[i];
        }
        else
        {
            return false;
        }
    }

    return options.skeletonPath && options.inputPath && options.outputPath;
}

static hkQuaternion getMirrorAxis(const char* axis)
{
    if (hkString::strCasecmp(axis, "y") == 0)
    {
        return hkQuaternion(0.0f, 1.0f, 0.0f, 0.0f);
    }
    if (hkString::strCasecmp(axis, "z") == 0)
    {
        return hkQuaternion(0.0f, 0.0f, 1.0f, 0.0f);
    }
    return hkQuaternion(1.0f, 0.0f, 0.0f, 0.0f);
}

static hkInt16 getTrackBone(const hkaAnimationBinding* binding, hkInt16 trackIndex)
{
    if (binding->m_transformTrackToBoneIndices.isEmpty())
    {
        return trackIndex;
    }
    return binding->m_transformTrackToBoneIndices[trackIndex];
}

static bool isRootLikeBone(const hkaSkeleton* skeleton, hkInt16 boneIndex)
{
    if (boneIndex < 0 || boneIndex >= skeleton->m_bones.getSize())
    {
        return false;
    }

    if (skeleton->m_parentIndices[boneIndex] < 0)
    {
        return true;
    }

    const char* name = skeleton->m_bones[boneIndex].m_name.cString();
    return hkString::strCasecmp(name, "Master") == 0 ||
        hkString::strCasecmp(name, "Root") == 0 ||
        hkString::strCasecmp(name, "root") == 0 ||
        hkString::strCasecmp(name, "ROOT") == 0;
}

static void reflectTransform(hkQsTransform& transform, const char* axis, const char* rootMode)
{
    const bool mirrorTranslation = hkString::strCasecmp(rootMode, "translation") == 0 || hkString::strCasecmp(rootMode, "full") == 0;
    const bool mirrorRotation = hkString::strCasecmp(rootMode, "rotation") == 0 || hkString::strCasecmp(rootMode, "full") == 0;
    if (!mirrorTranslation && !mirrorRotation)
    {
        return;
    }

    if (hkString::strCasecmp(axis, "y") == 0)
    {
        if (mirrorTranslation) transform.m_translation(1) = -transform.m_translation(1);
        if (mirrorRotation)
        {
            transform.m_rotation.m_vec(0) = -transform.m_rotation.m_vec(0);
            transform.m_rotation.m_vec(2) = -transform.m_rotation.m_vec(2);
        }
    }
    else if (hkString::strCasecmp(axis, "z") == 0)
    {
        if (mirrorTranslation) transform.m_translation(2) = -transform.m_translation(2);
        if (mirrorRotation)
        {
            transform.m_rotation.m_vec(0) = -transform.m_rotation.m_vec(0);
            transform.m_rotation.m_vec(1) = -transform.m_rotation.m_vec(1);
        }
    }
    else
    {
        if (mirrorTranslation) transform.m_translation(0) = -transform.m_translation(0);
        if (mirrorRotation)
        {
            transform.m_rotation.m_vec(1) = -transform.m_rotation.m_vec(1);
            transform.m_rotation.m_vec(2) = -transform.m_rotation.m_vec(2);
        }
    }
    if (mirrorRotation)
    {
        transform.m_rotation.normalize();
    }
}

static hkaInterleavedUncompressedAnimation* createTrackSwapMirrorAnimation(
    const hkaSkeleton* skeleton,
    const hkaAnimation* inputAnimation,
    const hkaAnimationBinding* inputBinding,
    const hkaMirroredSkeleton* mirroredSkeleton,
    const char* axis,
    const char* rootMode)
{
    const int numTransformTracks = inputAnimation->m_numberOfTransformTracks;
    const int numFloatTracks = inputAnimation->m_numberOfFloatTracks;
    const int numFrames = inputAnimation->getNumOriginalFrames();

    hkaInterleavedUncompressedAnimation* output = new hkaInterleavedUncompressedAnimation();
    output->m_duration = inputAnimation->m_duration;
    output->m_numberOfTransformTracks = numTransformTracks;
    output->m_numberOfFloatTracks = numFloatTracks;
    output->m_annotationTracks = inputAnimation->m_annotationTracks;
    output->m_transforms.setSize(numTransformTracks * numFrames);
    output->m_floats.setSize(numFloatTracks * numFrames);

    hkArray<hkQsTransform> sampledTransforms;
    sampledTransforms.setSize(numTransformTracks);
    hkArray<hkReal> sampledFloats;
    sampledFloats.setSize(numFloatTracks);

    for (int frame = 0; frame < numFrames; ++frame)
    {
        const hkReal time = (numFrames > 1) ? (inputAnimation->m_duration * hkReal(frame) / hkReal(numFrames - 1)) : 0.0f;
        inputAnimation->sampleTracks(time, sampledTransforms.begin(), numFloatTracks ? sampledFloats.begin() : HK_NULL);

        for (hkInt16 trackIndex = 0; trackIndex < numTransformTracks; ++trackIndex)
        {
            const hkInt16 boneIndex = getTrackBone(inputBinding, trackIndex);
            const hkInt16 pairedBoneIndex = mirroredSkeleton->getBonePair(boneIndex);
            const hkInt16 sourceTrackIndex = inputBinding->findTrackIndexFromBoneIndex(pairedBoneIndex);

            hkQsTransform value = sampledTransforms[sourceTrackIndex >= 0 ? sourceTrackIndex : trackIndex];
            if (pairedBoneIndex == boneIndex && isRootLikeBone(skeleton, boneIndex))
            {
                reflectTransform(value, axis, rootMode);
            }

            output->m_transforms[frame * numTransformTracks + trackIndex] = value;
        }

        for (int floatIndex = 0; floatIndex < numFloatTracks; ++floatIndex)
        {
            output->m_floats[frame * numFloatTracks + floatIndex] = sampledFloats[floatIndex];
        }
    }

    return output;
}

static bool loadResource(const char* path, const char* compendiumPath, hkRefPtr<hkResource>& resourceOut)
{
    printf("Loading %s%s%s...\n", path, compendiumPath ? " with compendium " : "", compendiumPath ? compendiumPath : "");
    fflush(stdout);
    hkSerialize::Load loader;
    if (compendiumPath)
    {
        if (loader.loadCompendium(compendiumPath).isFailure())
        {
            printf("Failed to load compendium '%s'.\n", compendiumPath);
            return false;
        }
    }

    resourceOut = loader.toOwnedResource(path);
    if (!resourceOut)
    {
        printf("Failed to load '%s'.\n", path);
        return false;
    }
    printf("Loaded %s.\n", path);
    fflush(stdout);
    return true;
}

static hkaAnimationContainer* findAnimationContainer(hkResource* resource)
{
    if (!resource)
    {
        return HK_NULL;
    }

    hkaAnimationContainer* direct = resource->getContents<hkaAnimationContainer>();
    if (direct)
    {
        return direct;
    }

    hkRootLevelContainer* root = resource->getContents<hkRootLevelContainer>();
    return root ? root->findObject<hkaAnimationContainer>() : HK_NULL;
}

static hkaSkeleton* findSkeleton(hkResource* resource)
{
    hkaSkeleton* direct = resource ? resource->getContents<hkaSkeleton>() : HK_NULL;
    if (direct)
    {
        return direct;
    }

    hkaAnimationContainer* container = findAnimationContainer(resource);
    if (container && !container->m_skeletons.isEmpty())
    {
        return container->m_skeletons[0];
    }

    hkRootLevelContainer* root = resource ? resource->getContents<hkRootLevelContainer>() : HK_NULL;
    return root ? root->findObject<hkaSkeleton>() : HK_NULL;
}

static hkaAnimationBinding* findBindingForAnimation(hkaAnimationContainer* container, hkaAnimation* animation)
{
    for (int i = 0; i < container->m_bindings.getSize(); ++i)
    {
        if (container->m_bindings[i] && container->m_bindings[i]->m_animation == animation)
        {
            return container->m_bindings[i];
        }
    }
    return container->m_bindings.isEmpty() ? HK_NULL : container->m_bindings[0].val();
}

static void addDefaultLeftRightTags(hkArray<hkStringPtr>& leftTags, hkArray<hkStringPtr>& rightTags)
{
    leftTags.pushBack(" L ");  rightTags.pushBack(" R ");
    leftTags.pushBack("_L_");  rightTags.pushBack("_R_");
    leftTags.pushBack("_l_");  rightTags.pushBack("_r_");
    leftTags.pushBack(".L.");  rightTags.pushBack(".R.");
    leftTags.pushBack(".l.");  rightTags.pushBack(".r.");
    leftTags.pushBack("-L-");  rightTags.pushBack("-R-");
    leftTags.pushBack("-l-");  rightTags.pushBack("-r-");
    leftTags.pushBack(" Left"); rightTags.pushBack(" Right");
    leftTags.pushBack(" left"); rightTags.pushBack(" right");
    leftTags.pushBack("Left");  rightTags.pushBack("Right");
    leftTags.pushBack("left");  rightTags.pushBack("right");
    leftTags.pushBack(" L");    rightTags.pushBack(" R");
    leftTags.pushBack(" l");    rightTags.pushBack(" r");
    leftTags.pushBack("_L");    rightTags.pushBack("_R");
    leftTags.pushBack("_l");    rightTags.pushBack("_r");
    leftTags.pushBack(".L");    rightTags.pushBack(".R");
    leftTags.pushBack(".l");    rightTags.pushBack(".r");
    leftTags.pushBack("-L");    rightTags.pushBack("-R");
    leftTags.pushBack("-l");    rightTags.pushBack("-r");
    leftTags.pushBack("L_");    rightTags.pushBack("R_");
    leftTags.pushBack("l_");    rightTags.pushBack("r_");
    leftTags.pushBack("L.");    rightTags.pushBack("R.");
    leftTags.pushBack("l.");    rightTags.pushBack("r.");
    leftTags.pushBack("L-");    rightTags.pushBack("R-");
    leftTags.pushBack("l-");    rightTags.pushBack("r-");
}

static hkResult saveMirroredAnimation(const hkaSkeleton* skeleton, hkaAnimation* animation, hkaAnimationBinding* binding, const char* outputPath, bool pc64)
{
    hkRootLevelContainer root;
    root.m_namedVariants.setSize(1);

    hkaAnimationContainer* outputContainer = new hkaAnimationContainer();
    outputContainer->m_skeletons.pushBack(const_cast<hkaSkeleton*>(skeleton));
    outputContainer->m_animations.pushBack(animation);
    outputContainer->m_bindings.pushBack(binding);

    root.m_namedVariants[0].set("Animation Data", outputContainer);
    outputContainer->removeReference();

    hkRefPtr<hkSerialize::WriteFormat> format;
    if (pc64)
    {
        format.setAndDontIncrementRefCount(new hkSerialize::TagfileWriteFormat("64m"));
    }
    else
    {
        format.setAndDontIncrementRefCount(new hkSerialize::TagfileWriteFormat());
    }

    return hkSerialize::Save().withFormatState(format).contentsPtr(&root, outputPath);
}

int hkMain(int argc, const char** argv)
{
    Options options;
    if (!parseOptions(argc, argv, options))
    {
        usage();
        return 1;
    }

    PlatformInit();
    hkMemoryRouter* memoryRouter = hkMemoryInitUtil::initDefault(hkMallocAllocator::m_defaultMallocAllocator);
    hkBaseSystem::init(memoryRouter, ErrorReport);

    int exitCode = 0;
    {
        hkRefPtr<hkResource> skeletonResource;
        hkRefPtr<hkResource> animationResource;

        if (!loadResource(options.skeletonPath, HK_NULL, skeletonResource) ||
            !loadResource(options.inputPath, options.compendiumPath, animationResource))
        {
            exitCode = 2;
        }
        else
        {
            hkaSkeleton* skeleton = findSkeleton(skeletonResource);
            hkaAnimationContainer* inputContainer = findAnimationContainer(animationResource);
            hkaAnimation* inputAnimation = (inputContainer && !inputContainer->m_animations.isEmpty()) ? inputContainer->m_animations[0].val() : HK_NULL;
            hkaAnimationBinding* inputBinding = (inputContainer && inputAnimation) ? findBindingForAnimation(inputContainer, inputAnimation) : HK_NULL;

            if (!skeleton || !inputContainer || !inputAnimation || !inputBinding)
            {
                printf("Missing required data. Skeleton: %s, animation container: %s, animation: %s, binding: %s.\n",
                    skeleton ? "yes" : "no",
                    inputContainer ? "yes" : "no",
                    inputAnimation ? "yes" : "no",
                    inputBinding ? "yes" : "no");
                exitCode = 3;
            }
            else
            {
                int maxBoundBone = -1;
                for (int trackIndex = 0; trackIndex < inputBinding->m_transformTrackToBoneIndices.getSize(); ++trackIndex)
                {
                    maxBoundBone = hkMath::max2(maxBoundBone, int(inputBinding->m_transformTrackToBoneIndices[trackIndex]));
                }
                printf("Skeleton bones: %d, animation transform tracks: %d, binding entries: %d, max bound bone: %d.\n",
                    skeleton->m_bones.getSize(),
                    int(inputAnimation->m_numberOfTransformTracks),
                    inputBinding->m_transformTrackToBoneIndices.getSize(),
                    maxBoundBone);
                fflush(stdout);

                if (maxBoundBone >= skeleton->m_bones.getSize())
                {
                    printf("Skeleton mismatch: binding references bone %d, but skeleton only has %d bones. Use the full animation skeleton named '%s'.\n",
                        maxBoundBone,
                        skeleton->m_bones.getSize(),
                        inputBinding->m_originalSkeletonName.cString());
                    exitCode = 3;
                    goto done;
                }

                hkArray<hkStringPtr> leftTags;
                hkArray<hkStringPtr> rightTags;
                addDefaultLeftRightTags(leftTags, rightTags);

                printf("Creating mirrored skeleton...\n");
                fflush(stdout);
                hkRefPtr<hkaMirroredSkeleton> mirroredSkeleton;
                mirroredSkeleton.setAndDontIncrementRefCount(new hkaMirroredSkeleton(skeleton));
                printf("Computing bone pairs...\n");
                fflush(stdout);
                mirroredSkeleton->computeBonePairingFromNames(leftTags, rightTags);
                const hkQuaternion mirrorAxis = getMirrorAxis(options.axis);
                if (hkString::strCasecmp(options.invariantMode, "fixed") == 0)
                {
                    for (int boneIndex = -1; boneIndex < skeleton->m_bones.getSize(); ++boneIndex)
                    {
                        mirroredSkeleton->setBoneInvariant(hkInt16(boneIndex), mirrorAxis);
                    }
                }
                else
                {
                    mirroredSkeleton->setAllBoneInvariantsFromReferencePose(mirrorAxis, 0.001f);
                }

                printf("Baking mirrored animation...\n");
                fflush(stdout);
                hkRefPtr<hkaInterleavedUncompressedAnimation> bakedAnimation;
                hkRefPtr<hkaAnimationBinding> bakedBindingRef;

                if (options.sdkMirror)
                {
                    printf("Using SDK mirrored-animation bake.\n");
                    fflush(stdout);
                    hkaMirroredAnimation mirroredAnimation(inputAnimation, inputBinding, mirroredSkeleton);
                    hkRefPtr<hkaAnimationBinding> mirroredBinding;
                    mirroredBinding.setAndDontIncrementRefCount(mirroredAnimation.createMirroredBinding());
                    bakedAnimation.setAndDontIncrementRefCount(new hkaInterleavedUncompressedAnimation(mirroredAnimation));
                    hkaAnimationBinding* bakedBinding = new hkaAnimationBinding(*mirroredBinding);
                    bakedBinding->m_animation = bakedAnimation;
                    bakedBindingRef.setAndDontIncrementRefCount(bakedBinding);
                }
                else
                {
                    printf("Using track-swap bake.\n");
                    fflush(stdout);
                    bakedAnimation.setAndDontIncrementRefCount(createTrackSwapMirrorAnimation(skeleton, inputAnimation, inputBinding, mirroredSkeleton, options.axis, options.rootMode));
                    hkaAnimationBinding* bakedBinding = new hkaAnimationBinding(*inputBinding);
                    bakedBinding->m_animation = bakedAnimation;
                    bakedBindingRef.setAndDontIncrementRefCount(bakedBinding);
                }

                printf("Saving mirrored animation...\n");
                fflush(stdout);
                if (saveMirroredAnimation(skeleton, bakedAnimation, bakedBindingRef, options.outputPath, options.pc64).isFailure())
                {
                    printf("Failed to save '%s'.\n", options.outputPath);
                    exitCode = 4;
                }
                else
                {
                    printf("Saved mirrored animation '%s' (%d transform tracks, %d float tracks, %d frames).\n",
                        options.outputPath,
                        int(bakedAnimation->m_numberOfTransformTracks),
                        int(bakedAnimation->m_numberOfFloatTracks),
                        bakedAnimation->getNumOriginalFrames());
                }
            }
        }
    }

done:
    hkBaseSystem::quit();
    hkMemoryInitUtil::quit();
    PlatformQuit();
    return exitCode;
}

// [id=keycode]
#include <Common/Base/KeyCode.h>

#undef HK_FEATURE_PRODUCT_AI
#define HK_FEATURE_PRODUCT_ANIMATION
#undef HK_FEATURE_PRODUCT_CLOTH
#undef HK_FEATURE_PRODUCT_DESTRUCTION_2012
#undef HK_FEATURE_PRODUCT_DESTRUCTION
#undef HK_FEATURE_PRODUCT_BEHAVIOR
#undef HK_FEATURE_PRODUCT_PHYSICS_2012
#undef HK_FEATURE_PRODUCT_FX
#undef HK_FEATURE_PRODUCT_MILSIM
#undef HK_FEATURE_PRODUCT_NEW_TOOLS
#undef HK_FEATURE_PRODUCT_CONVEX_DECOMPOSITION

#define HK_FEATURE_PRODUCT_PHYSICS
#define HK_SERIALIZE_MIN_COMPATIBLE_VERSION Current

#include <Common/Base/Config/hkProductFeatures.cxx>
#include <Common/Base/System/Init/PlatformInit.cxx>
