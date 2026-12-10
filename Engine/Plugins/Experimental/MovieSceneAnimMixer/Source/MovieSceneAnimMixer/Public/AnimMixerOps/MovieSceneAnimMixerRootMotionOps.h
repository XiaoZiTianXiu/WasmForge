// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimMixerNodes/MovieSceneAnimMixerOpNode.h"
#include "CoreTypes.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Misc/EnumClassFlags.h"
#include "Systems/MovieSceneRootMotionSystem.h"
#include "Templates/SharedPointer.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"

#include "MovieSceneAnimMixerRootMotionOps.generated.h"

struct FMovieSceneMixerRootMotionComponentData;

namespace UE::MovieScene
{

/**
 * Blends the root attributes two poses carry, from the base towards the layer.
 *
 * Sequencer's root transform and root motion delta are carried outside the pose's declared attribute
 * set, and an interpolation only touches what that set declares, so blending them is done here or
 * not at all. Left alone, one side's root simply survives, which reads as the root snapping between
 * contributors.
 */
MOVIESCENEANIMMIXER_API void BlendRootMotionAttributes(
	const UE::UAF::FPoseValueBundleCoWRef& Base,
	const UE::UAF::FPoseValueBundleCoWRef& Layer,
	float Alpha,
	UE::UAF::FPoseValueBundleCoWRef& Output);

/**
 * The weighted average, aware of the root transform.
 *
 * Sequencer carries its root transform outside the pose's declared attribute set, and the stock
 * blend ops only touch what a pose declares, so they hand it through untouched. Left alone, the
 * first contributor's root survives the whole average instead of being weighted with the rest.
 * These three delegate to the stock ops for the pose and carry the root themselves.
 */
struct FMovieSceneBlendOverwriteWithRootMotionAnimOp : public UE::UAF::FUAFAnimOp
{
	// Like the stock op, this outputs a partial weighted sum, FMovieSceneSanitizeWithRootMotionAnimOp normalizes it once the run is closed
	static constexpr bool bProducesUnnormalizedRotations = true;

	MOVIESCENEANIMMIXER_API FMovieSceneBlendOverwriteWithRootMotionAnimOp();

	MOVIESCENEANIMMIXER_API virtual void EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator) override;

	float ScaleFactor = 1.0f;
};

struct FMovieSceneAccumulateWithRootMotionAnimOp : public UE::UAF::FUAFAnimOp
{
	// Like the stock op, this outputs a partial weighted sum, FMovieSceneSanitizeWithRootMotionAnimOp normalizes it once the run is closed
	static constexpr bool bProducesUnnormalizedRotations = true;

	MOVIESCENEANIMMIXER_API FMovieSceneAccumulateWithRootMotionAnimOp();

	MOVIESCENEANIMMIXER_API virtual void EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator) override;

	float ScaleFactor = 0.0f;
};

/**
 * Applies an additive layer, carrying the root motion across with it.
 *
 * The stock additive only touches what the pose declares, and Sequencer's root motion is carried
 * outside that, so an additive layer would otherwise lose whatever root motion it contributes.
 */
struct FMovieSceneApplyAdditiveWithRootMotionAnimOp : public UE::UAF::FUAFAnimOp
{
	MOVIESCENEANIMMIXER_API FMovieSceneApplyAdditiveWithRootMotionAnimOp();

	MOVIESCENEANIMMIXER_API virtual void EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator) override;

	float AdditiveWeight = 1.0f;
};

/** Renormalises the average, including the root rotation the accumulate left unnormalised. */
struct FMovieSceneSanitizeWithRootMotionAnimOp : public UE::UAF::FUAFAnimOp
{
	MOVIESCENEANIMMIXER_API FMovieSceneSanitizeWithRootMotionAnimOp();

	MOVIESCENEANIMMIXER_API virtual void EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator) override;
};

/**
 * Moves a pose's root motion out of the root bone and onto the root transform attribute, so that
 * downstream blends see bone 0 at identity and a separate, weighted root transform.
 */
struct FMovieSceneExtractRootMotionAnimOp : public UE::UAF::FUAFAnimOp
{
	MOVIESCENEANIMMIXER_API FMovieSceneExtractRootMotionAnimOp();

	MOVIESCENEANIMMIXER_API virtual void EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator) override;

	EMovieSceneRootMotionSource Source = EMovieSceneRootMotionSource::RootBone;
};

/**
 * Rewrites the root transform attribute through the conversions the mixer's root motion policy
 * resolved for this entry. Every step is optional and gated by Conversions.
 */
struct FMovieSceneConvertRootMotionToWorldSpaceAnimOp : public UE::UAF::FUAFAnimOp
{
	using ESpaceConversions = FAnimNextConvertRootMotionToWorldSpaceTask::ESpaceConversions;

	MOVIESCENEANIMMIXER_API FMovieSceneConvertRootMotionToWorldSpaceAnimOp();

	MOVIESCENEANIMMIXER_API virtual void EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator) override;

	TWeakPtr<FMovieSceneMixerRootMotionComponentData> WeakRootMotionData;
	FTransform RootTransform = FTransform::Identity;
	FTransform TransformOrigin = FTransform::Identity;
	FVector RootOffsetOrigin = FVector::ZeroVector;
	FTransform AnimSpaceAccumulatedTransform = FTransform::Identity;
	FTransform InitialAnimRootTransform = FTransform::Identity;
	FTransform BoneMatchTransform = FTransform::Identity;
	ESpaceConversions Conversions = ESpaceConversions::None;

	/** Bake-only capture slots. When set, the pre-conversion values are written back for editor tooling. */
	TSharedPtr<FTransform> CaptureAnimSpaceRoot;
	TSharedPtr<FTransform> CaptureAnimSpaceAccumulated;
	TSharedPtr<FMovieSceneMixerRootMotionCapture> CaptureRootMotion;
};

/**
 * Consumes the root transform attribute and sends it to its authored destination: the root bone,
 * or the component or actor transform.
 */
struct FMovieSceneStoreRootTransformAnimOp : public UE::UAF::FUAFAnimOp
{
	MOVIESCENEANIMMIXER_API FMovieSceneStoreRootTransformAnimOp();

	MOVIESCENEANIMMIXER_API virtual void EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator) override;

	TWeakPtr<FMovieSceneMixerRootMotionComponentData> WeakRootMotionData;
	bool bComponentHasKeyedTransform = false;
	bool bRootComponentHasKeyedTransform = false;

	/** Forces the root-bone destination regardless of the authored target. Used by bus mixers and bake. */
	bool bForceRootBoneDestination = false;
};

/** Sets the root transform attribute to an already-resolved value. Used for root motion gaps. */
struct FMovieSceneSetRootTransformAttributeAnimOp : public UE::UAF::FUAFAnimOp
{
	MOVIESCENEANIMMIXER_API FMovieSceneSetRootTransformAttributeAnimOp();

	MOVIESCENEANIMMIXER_API virtual void EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator) override;

	FTransform Transform = FTransform::Identity;
};

/**
 * Writes the root transform attribute onto bone 0.
 *
 * Needed by producers that read bone 0 to drive their own hierarchy, such as a layered Control Rig,
 * which would otherwise see a root left at identity by extraction.
 */
struct FMovieSceneBakeRootAttributeToBoneAnimOp : public UE::UAF::FUAFAnimOp
{
	MOVIESCENEANIMMIXER_API FMovieSceneBakeRootAttributeToBoneAnimOp();

	MOVIESCENEANIMMIXER_API virtual void EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator) override;

	TWeakPtr<FMovieSceneMixerRootMotionComponentData> WeakRootMotionData;
};

/**
 * Places a root transform resolved outside the sequence onto the root bone.
 *
 * A producer that works out where the character should be from something other than the animation,
 * such as a warp towards an authored target, writes it here and lets the usual extraction lift it
 * onto the root transform attribute alongside every other section's.
 */
struct FMovieSceneSetRootBoneAnimOp : public UE::UAF::FUAFAnimOp
{
	MOVIESCENEANIMMIXER_API FMovieSceneSetRootBoneAnimOp();

	MOVIESCENEANIMMIXER_API virtual void EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator) override;

	FTransform RootTransform = FTransform::Identity;

	/** Marks this pose's root motion as the one that wins outright rather than being blended. */
	bool bRootMotionIsAuthoritative = false;
};

/**
 * Applies a root motion transform the common animation track resolved ahead of evaluation.
 *
 * The track computes where the root should be from its own curves rather than from the sequence, so
 * the sampled root is replaced outright and published as the root transform attribute. When the
 * override targets a child of the root, the root's own animated value becomes the root motion so
 * that swapping the root bone still behaves.
 */
struct FMovieSceneApplyRootMotionOverrideAnimOp : public UE::UAF::FUAFAnimOp
{
	MOVIESCENEANIMMIXER_API FMovieSceneApplyRootMotionOverrideAnimOp();

	MOVIESCENEANIMMIXER_API virtual void EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator) override;

	FTransform RootMotion = FTransform::Identity;
	int32 ChildBoneIndex = INDEX_NONE;
	bool bBlendFirstChildOfRoot = false;
};

/**
 * Blends two poses while keeping root motion authoritative rather than interpolating it.
 *
 * Interpolating a root transform against a layer that has none pulls it toward identity, so the
 * winning side's root attributes are restored over the blended result.
 */
struct FMovieSceneBlendTwoPreserveRootMotionAnimOp : public UE::UAF::FUAFAnimOp
{
	MOVIESCENEANIMMIXER_API FMovieSceneBlendTwoPreserveRootMotionAnimOp();

	MOVIESCENEANIMMIXER_API virtual void EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator) override;

	float InterpolationAlpha = 0.0f;
};

} // namespace UE::MovieScene

/** Description for FMovieSceneExtractRootMotionAnimOp. */
USTRUCT(meta=(Hidden))
struct FMovieSceneExtractRootMotionOpDesc : public FMovieSceneAnimMixerOpDesc
{
	GENERATED_BODY()

	MOVIESCENEANIMMIXER_API virtual TUniquePtr<UE::UAF::FUAFAnimOp> CreateOp() const override;
	MOVIESCENEANIMMIXER_API virtual void RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const override;

	EMovieSceneRootMotionSource Source = EMovieSceneRootMotionSource::RootBone;
};

/** Description for FMovieSceneConvertRootMotionToWorldSpaceAnimOp. */
USTRUCT(meta=(Hidden))
struct FMovieSceneConvertRootMotionToWorldSpaceOpDesc : public FMovieSceneAnimMixerOpDesc
{
	GENERATED_BODY()

	MOVIESCENEANIMMIXER_API virtual TUniquePtr<UE::UAF::FUAFAnimOp> CreateOp() const override;
	MOVIESCENEANIMMIXER_API virtual void RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const override;

	UE::MovieScene::FMovieSceneConvertRootMotionToWorldSpaceAnimOp Settings;
};

/** Description for FMovieSceneStoreRootTransformAnimOp. */
USTRUCT(meta=(Hidden))
struct FMovieSceneStoreRootTransformOpDesc : public FMovieSceneAnimMixerOpDesc
{
	GENERATED_BODY()

	MOVIESCENEANIMMIXER_API virtual TUniquePtr<UE::UAF::FUAFAnimOp> CreateOp() const override;
	MOVIESCENEANIMMIXER_API virtual void RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const override;

	TWeakPtr<FMovieSceneMixerRootMotionComponentData> WeakRootMotionData;
	bool bComponentHasKeyedTransform = false;
	bool bRootComponentHasKeyedTransform = false;
	bool bForceRootBoneDestination = false;
};

/** Description for FMovieSceneSetRootTransformAttributeAnimOp. */
USTRUCT(meta=(Hidden))
struct FMovieSceneSetRootTransformAttributeOpDesc : public FMovieSceneAnimMixerOpDesc
{
	GENERATED_BODY()

	MOVIESCENEANIMMIXER_API virtual TUniquePtr<UE::UAF::FUAFAnimOp> CreateOp() const override;
	MOVIESCENEANIMMIXER_API virtual void RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const override;

	FTransform Transform = FTransform::Identity;
};

/** Description for FMovieSceneSetRootBoneAnimOp. */
USTRUCT(meta=(Hidden))
struct FMovieSceneSetRootBoneOpDesc : public FMovieSceneAnimMixerOpDesc
{
	GENERATED_BODY()

	MOVIESCENEANIMMIXER_API virtual TUniquePtr<UE::UAF::FUAFAnimOp> CreateOp() const override;
	MOVIESCENEANIMMIXER_API virtual void RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const override;

	UPROPERTY()
	FTransform RootTransform = FTransform::Identity;

	UPROPERTY()
	bool bRootMotionIsAuthoritative = false;
};

/** Description for FMovieSceneApplyRootMotionOverrideAnimOp. */
USTRUCT(meta=(Hidden))
struct FMovieSceneApplyRootMotionOverrideOpDesc : public FMovieSceneAnimMixerOpDesc
{
	GENERATED_BODY()

	MOVIESCENEANIMMIXER_API virtual TUniquePtr<UE::UAF::FUAFAnimOp> CreateOp() const override;
	MOVIESCENEANIMMIXER_API virtual void RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const override;

	UPROPERTY()
	FTransform RootMotion = FTransform::Identity;

	UPROPERTY()
	int32 ChildBoneIndex = INDEX_NONE;

	UPROPERTY()
	bool bBlendFirstChildOfRoot = false;
};

/** Description for FMovieSceneBakeRootAttributeToBoneAnimOp. */
USTRUCT(meta=(Hidden))
struct FMovieSceneBakeRootAttributeToBoneOpDesc : public FMovieSceneAnimMixerOpDesc
{
	GENERATED_BODY()

	MOVIESCENEANIMMIXER_API virtual TUniquePtr<UE::UAF::FUAFAnimOp> CreateOp() const override;
	MOVIESCENEANIMMIXER_API virtual void RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const override;

	TWeakPtr<FMovieSceneMixerRootMotionComponentData> WeakRootMotionData;
};
