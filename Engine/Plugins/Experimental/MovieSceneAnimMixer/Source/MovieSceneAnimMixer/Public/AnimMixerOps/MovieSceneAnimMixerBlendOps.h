// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimMixerNodes/MovieSceneAnimMixerOpNode.h"
#include "BindableValue/UAFBindableTypes.h"
#include "CoreTypes.h"
#include "EvaluationVM/EvaluationTask.h"
#include "UAF/ValueRuntime/ValueBundle.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "UObject/ObjectPtr.h"

#include "MovieSceneAnimMixerBlendOps.generated.h"

class UMirrorDataTable;
class USkeleton;
struct FAnimNextGraphLODPose;

namespace UE::MovieScene
{

/** Blends its second input into its first per bone, against weights the mask system accumulated. */
struct FMovieSceneMaskedLayerBlendAnimOp : public UE::UAF::FUAFAnimOp
{
	MOVIESCENEANIMMIXER_API FMovieSceneMaskedLayerBlendAnimOp();

	MOVIESCENEANIMMIXER_API virtual void EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator) override;

	TArray<float> BoneWeights;
	TMap<FName, float> CurveWeights;
	TMap<FName, float> AttributeWeights;
	TWeakObjectPtr<USkeleton> MaskSkeleton;
	float LayerWeight = 1.0f;

private:

	/** Rebuilt when the pose's shape changes, since the weights are bound to its bone set. */
	TOptional<UE::UAF::FValueBundleHeap> PerValueWeights;

	/** Restores the share of the pose beneath that bones outside the mask's weight array keep. */
	TOptional<UE::UAF::FValueBundleHeap> UnmaskedBaseWeights;
};

} // namespace UE::MovieScene

/** Scales the pose it wraps. Seeds a weighted average across overlapping sections. */
USTRUCT(meta=(Hidden))
struct FMovieSceneBlendOverwriteOpDesc : public FMovieSceneAnimMixerOpDesc
{
	GENERATED_BODY()

	MOVIESCENEANIMMIXER_API virtual TUniquePtr<UE::UAF::FUAFAnimOp> CreateOp() const override;
	MOVIESCENEANIMMIXER_API virtual void RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const override;

	/** How much of this contribution the average takes. Changes every frame as easing moves. */
	UPROPERTY()
	FBindableFloat Scale = 1.0f;
};

/**
 * Blends the layer it wraps into the pose beneath it, per bone, against a mask.
 *
 * The weights are what the mask system accumulated across every mask section contributing to the
 * layer, which is why they arrive as an array rather than as a mask asset: no single asset describes
 * two masks eased against each other.
 */
USTRUCT(meta=(Hidden))
struct FMovieSceneMaskedLayerBlendOpDesc : public FMovieSceneAnimMixerOpDesc
{
	GENERATED_BODY()

	MOVIESCENEANIMMIXER_API virtual TUniquePtr<UE::UAF::FUAFAnimOp> CreateOp() const override;
	MOVIESCENEANIMMIXER_API virtual void RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const override;

	/**
	 * How much of the layer each bone takes, indexed by bone on MaskSkeleton.
	 *
	 * 1 passes the layer through, 0 keeps the pose beneath. The layer's own weight is applied on top
	 * of these rather than baked into them, so a bone the mask does not mention still fades with the
	 * layer.
	 */
	TArray<float> BoneWeights;

	/** The skeleton BoneWeights is indexed against, used to match bones to the pose being blended. */
	TWeakObjectPtr<USkeleton> MaskSkeleton;

	/**
	 * How much of the layer each named curve takes, for the curves the mask damps.
	 *
	 * A curve the mask does not mention is not listed and takes the layer whole, which is what an
	 * unmasked blend does to every value.
	 */
	TMap<FName, float> CurveWeights;

	/** How much of the layer each named custom attribute takes, on the same terms as CurveWeights. */
	TMap<FName, float> AttributeWeights;

	/** How much of the layer as a whole is taken, on top of the per-bone weights above. */
	UPROPERTY()
	FBindableFloat LayerWeight = 1.0f;
};

/** Renormalizes rotations after a run of unnormalized accumulation. */
USTRUCT(meta=(Hidden))
struct FMovieSceneSanitizeOpDesc : public FMovieSceneAnimMixerOpDesc
{
	GENERATED_BODY()

	MOVIESCENEANIMMIXER_API virtual TUniquePtr<UE::UAF::FUAFAnimOp> CreateOp() const override;
};

/** Mirrors the pose it wraps. */
USTRUCT(meta=(Hidden))
struct FMovieSceneMirrorOpDesc : public FMovieSceneAnimMixerOpDesc
{
	GENERATED_BODY()

	MOVIESCENEANIMMIXER_API virtual TUniquePtr<UE::UAF::FUAFAnimOp> CreateOp() const override;
	MOVIESCENEANIMMIXER_API virtual void RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const override;

	UPROPERTY()
	TObjectPtr<UMirrorDataTable> MirrorDataTable;
};

/**
 * Adds this contribution to the running average beneath it.
 *
 * A modifier rather than a two-input node: its own pose comes from the child it wraps, and the total
 * it blends into is whatever the contributions before it left on the stack.
 */
USTRUCT(meta=(Hidden))
struct FMovieSceneAccumulateOpDesc : public FMovieSceneAnimMixerOpDesc
{
	GENERATED_BODY()

	MOVIESCENEANIMMIXER_API virtual TUniquePtr<UE::UAF::FUAFAnimOp> CreateOp() const override;
	MOVIESCENEANIMMIXER_API virtual void RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const override;

	/** How much of this contribution the average takes. Changes every frame as easing moves. */
	UPROPERTY()
	FBindableFloat Scale = 0.0f;
};

/** Applies this contribution as an additive on top of what is beneath it. */
USTRUCT(meta=(Hidden))
struct FMovieSceneApplyAdditiveOpDesc : public FMovieSceneAnimMixerOpDesc
{
	GENERATED_BODY()

	MOVIESCENEANIMMIXER_API virtual TUniquePtr<UE::UAF::FUAFAnimOp> CreateOp() const override;
	MOVIESCENEANIMMIXER_API virtual void RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const override;

	/** How strongly the additive is applied. Changes every frame as easing moves. */
	UPROPERTY()
	FBindableFloat Weight = 1.0f;
};

/** Blends this contribution over what is beneath it while keeping root motion authoritative. */
USTRUCT(meta=(Hidden))
struct FMovieSceneBlendTwoPreserveRootMotionOpDesc : public FMovieSceneAnimMixerOpDesc
{
	GENERATED_BODY()

	MOVIESCENEANIMMIXER_API virtual TUniquePtr<UE::UAF::FUAFAnimOp> CreateOp() const override;
	MOVIESCENEANIMMIXER_API virtual void RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const override;

	/** How much of this layer is taken over what is beneath it. Changes every frame as easing moves. */
	UPROPERTY()
	FBindableFloat Weight = 0.0f;
};

/**
 * Blends one of its two children over the other while keeping root motion authoritative.
 *
 * The two-input form, for a crossfade whose sides are both its own children rather than something
 * left on the stack by an earlier contribution.
 */
USTRUCT(meta=(Hidden))
struct FMovieSceneBlendTwoPreserveRootMotionCombineDesc : public FMovieSceneAnimMixerCombineDesc
{
	GENERATED_BODY()

	MOVIESCENEANIMMIXER_API virtual TUniquePtr<UE::UAF::FUAFAnimOp> CreateOp() const override;
	MOVIESCENEANIMMIXER_API virtual void RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const override;

	/** Where the crossfade stands. Changes every frame while the transition runs. */
	UPROPERTY()
	FBindableFloat Weight = 0.0f;
};

/** Contributes the skeleton's reference pose. Used to seed a self-contained program. */
USTRUCT(meta=(Hidden))
struct FMovieSceneReferencePoseDesc : public UE::UAF::FUAFAnimNodeDesc
{
	GENERATED_BODY()

	MOVIESCENEANIMMIXER_API virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;
};

/**
 * Stands in for the pose the mixer layers on top of: the pose its host hands in, or a reference pose
 * when there is none, as in a bake or a bus.
 */
USTRUCT(meta=(Hidden))
struct FMovieSceneMixerBasePoseDesc : public UE::UAF::FUAFModifierAnimNodeDesc
{
	GENERATED_BODY()

	/**
	 * Whether this is the tree's base pose, and so may take the pose the tree was handed as its own.
	 * Only the emitter that seeds a tree sets this; elsewhere a base pose has sibling contributions
	 * beneath it instead, and keeps producing a reference pose.
	 */
	UPROPERTY()
	bool bAdoptsIncomingPose = false;

	MOVIESCENEANIMMIXER_API virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;
};

namespace UE::MovieScene
{

/**
 * Replaces the empty pose beneath it with one supplied from outside the tree, bones, curves and
 * custom attributes alike.
 *
 * Pushes a reference pose while no pose is set.
 */
struct FMovieSceneExternalPoseAnimOp : public UE::UAF::FUAFAnimOp
{
	MOVIESCENEANIMMIXER_API FMovieSceneExternalPoseAnimOp();

	MOVIESCENEANIMMIXER_API virtual void EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator) override;

	/** Non-owning, and only valid for the evaluation it was set for. */
	const FAnimNextGraphLODPose* Pose = nullptr;

	/** Mirrors bAdoptsIncomingPose on the description this op belongs to. */
	bool bAdoptsIncomingPose = false;
};

/**
 * Contributes the reference pose of whatever the evaluation context is producing values for.
 *
 * The bundle is fully initialised, which is what separates this from a null op: a null op pushes no
 * values at all, and everything downstream that meets one skips the blend rather than blending
 * against bind pose transforms.
 */
struct FMovieSceneReferencePoseAnimOp : public UE::UAF::FUAFAnimOp
{
	MOVIESCENEANIMMIXER_API FMovieSceneReferencePoseAnimOp();

	/** Holds no state between evaluations, so every leaf that needs one can share this instance. */
	MOVIESCENEANIMMIXER_API static FMovieSceneReferencePoseAnimOp* Get();

	MOVIESCENEANIMMIXER_API virtual void EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator) override;
};

/** Leaf that contributes a reference pose and nothing else. */
struct FMovieSceneReferencePoseNode : public UE::UAF::FUAFAnimNode
{
	typedef FMovieSceneReferencePoseDesc DescType;

	MOVIESCENEANIMMIXER_API explicit FMovieSceneReferencePoseNode(
		UE::UAF::FUAFAnimGraphUpdateContext& Context,
		const FMovieSceneReferencePoseDesc& InDesc);
};

/**
 * Supplies the pose the mixer layers over.
 *
 * A host finds this node in the mixer's tree and supplies its own evaluated pose with
 * SetExternalPose, so the mixer layers over the host's animation. With none supplied, this reads
 * as a reference pose.
 */
struct FMovieSceneMixerBasePoseNode : public UE::UAF::FUAFModifierAnimNode
{
	typedef FMovieSceneMixerBasePoseDesc DescType;

	static constexpr UE::UAF::FUAFAnimNodeInterfaceId InterfaceId =
		UE::UAF::FUAFAnimNodeInterfaceId::MakeFromString(TEXT("FMovieSceneMixerBasePoseNode"));

	MOVIESCENEANIMMIXER_API explicit FMovieSceneMixerBasePoseNode(
		UE::UAF::FUAFAnimGraphUpdateContext& Context,
		const FMovieSceneMixerBasePoseDesc& InDesc);

	/**
	 * Supplies the pose the mixer layers over, for a host that evaluates its own animation rather
	 * than exposing it as a subtree.
	 *
	 * The pose must stay alive across the update and evaluation that follow. A grafted subtree takes
	 * precedence, and null restores the reference pose.
	 */
	MOVIESCENEANIMMIXER_API void SetExternalPose(const FAnimNextGraphLODPose* InPose);

	//~ Begin FUAFAnimNode interface
	MOVIESCENEANIMMIXER_API virtual void* GetInterface(
		UE::UAF::FUAFAnimNodeInterfaceId Id,
		UE::UAF::FUAFAnimNodeVisitorStack& VisitorStack) override;
	MOVIESCENEANIMMIXER_API virtual void PreUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context) override;
	MOVIESCENEANIMMIXER_API virtual void PostUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context) override;
	//~ End FUAFAnimNode interface

private:

	/** Pushes ExternalPose, or a reference pose when there is none. */
	FMovieSceneExternalPoseAnimOp ExternalPoseOp;

	const FAnimNextGraphLODPose* ExternalPose = nullptr;

	/** Whether the graph's own clock was put back for the pose beneath, and so owes the context a pop. */
	bool bRestoredGraphClock = false;
};

} // namespace UE::MovieScene
