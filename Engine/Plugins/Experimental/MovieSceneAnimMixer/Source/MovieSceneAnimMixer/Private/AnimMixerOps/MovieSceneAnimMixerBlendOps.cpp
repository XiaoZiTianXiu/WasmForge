// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMixerOps/MovieSceneAnimMixerBlendOps.h"
#include "AnimMixerDescReconcile.h"

#include "AnimMixerNodes/MovieSceneAnimMixerContainerNode.h"
#include "AnimMixerOps/MovieSceneAnimMixerRootMotionOps.h"
#include "AnimMixerComponentTypes.h"
#include "Animation/AnimRootMotionProvider.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "Animation/Skeleton.h"
#include "Containers/BitArray.h"
#include "UAF/ValueRuntime/Transformers/Accumulate.h"
#include "UAF/ValueRuntime/Transformers/Interpolate.h"
#include "UAF/ValueRuntime/Transformers/Normalize.h"
#include "AnimOps/UAFMirrorAnimOp.h"
#include "Graph/AnimNext_LODPose.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/AnimOps/UAFApplyAdditiveAnimOp.h"
#include "UAF/AnimOps/UAFBlendAccumulateAnimOp.h"
#include "UAF/AnimOps/UAFBlendOverwriteAnimOp.h"
#include "UAF/AnimOps/UAFNormalizeAnimOp.h"
#include "UAF/ValueRuntime/InteropUtils.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneAnimMixerBlendOps)

TUniquePtr<UE::UAF::FUAFAnimOp> FMovieSceneBlendOverwriteOpDesc::CreateOp() const
{
	return MakeUnique<UE::MovieScene::FMovieSceneBlendOverwriteWithRootMotionAnimOp>();
}

void FMovieSceneBlendOverwriteOpDesc::RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const
{
	static_cast<UE::MovieScene::FMovieSceneBlendOverwriteWithRootMotionAnimOp&>(Op).ScaleFactor = Scale.GetValue(Variables);
}

TUniquePtr<UE::UAF::FUAFAnimOp> FMovieSceneMaskedLayerBlendOpDesc::CreateOp() const
{
	TUniquePtr<UE::MovieScene::FMovieSceneMaskedLayerBlendAnimOp> Op =
		MakeUnique<UE::MovieScene::FMovieSceneMaskedLayerBlendAnimOp>();

	// Built before any update has run, so there is no owner yet and the weight starts at its constant.
	RefreshOp(*Op, nullptr);
	return Op;
}

void FMovieSceneMaskedLayerBlendOpDesc::RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const
{
	// The mask is re-accumulated every frame, from sections whose easing is still moving, so the op
	// takes this frame's weights rather than keeping whichever it was built with.
	UE::MovieScene::FMovieSceneMaskedLayerBlendAnimOp& MaskedOp =
		static_cast<UE::MovieScene::FMovieSceneMaskedLayerBlendAnimOp&>(Op);

	MaskedOp.BoneWeights = BoneWeights;
	MaskedOp.CurveWeights = CurveWeights;
	MaskedOp.AttributeWeights = AttributeWeights;
	MaskedOp.MaskSkeleton = MaskSkeleton;
	MaskedOp.LayerWeight = LayerWeight.GetValue(Variables);
}

namespace UE::MovieScene
{

FMovieSceneMaskedLayerBlendAnimOp::FMovieSceneMaskedLayerBlendAnimOp()
	: UE::UAF::FUAFAnimOp(2, 1)
{
	InitializeAs<FMovieSceneMaskedLayerBlendAnimOp>();
}

void FMovieSceneMaskedLayerBlendAnimOp::EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator)
{
	using namespace UE::UAF;

	TUAFStack<FPoseValueBundleCoWRef>& Stack = Evaluator.GetEvaluationStack();

	FPoseValueBundleCoWRef LayerRef = Stack.Pop();
	FPoseValueBundleCoWRef BaseRef = Stack.Pop();

	const FPoseValueBundle& Base = BaseRef.Get();
	const FPoseValueBundle& Layer = LayerRef.Get();

	const float EasedLayerWeight = FMath::Clamp(LayerWeight, 0.0f, 1.0f);

	// A layer that contributes nothing leaves the pose beneath untouched, mask or not.
	if (!FAnimWeight::IsRelevant(EasedLayerWeight))
	{
		Stack.Push(MoveTemp(BaseRef));
		return;
	}

	if (Base.IsEmpty())
	{
		if (Layer.IsEmpty())
		{
			Stack.Push(MoveTemp(LayerRef));
			return;
		}

		check(BaseRef.IsMutable());
		BaseRef.GetMutable().InitPoseWithValueSpace(Layer.GetValueSpace());
	}
	else if (Layer.IsEmpty())
	{
		check(LayerRef.IsMutable());
		LayerRef.GetMutable().InitPoseWithValueSpace(Base.GetValueSpace());
	}

	// The interpolation reads both sides through one set, so they have to agree on its shape.
	check(&Base.GetNamedSet() == &Layer.GetNamedSet());

	const FNamedSetSchema& NamedSet = Evaluator.GetActiveNamedSet();
	if (!PerValueWeights.IsSet() || &PerValueWeights->GetNamedSet() != &NamedSet)
	{
		PerValueWeights = FValueBundleHeap(NamedSet);
		PerValueWeights->SetValueSpace(FValueSpace(EValueSpaceType::Local));
	}
	else
	{
		PerValueWeights->Reset(NamedSet);
	}

	const FAttributeMappingKey MappingKey =
		FAttributeMappingKey::MakeFromTo<FBoneTransformAnimationAttribute, FFloatAnimationAttribute>();
	TBoundValueMap<FFloatAnimationAttribute>* BoneWeightsMap =
		PerValueWeights->GetBoundValueMaps().FindOrAdd<FFloatAnimationAttribute>(MappingKey);

	const USkeleton* Skeleton = MaskSkeleton.Get();
	const FTypedSetSchema* BoneTransforms = NamedSet.FindTypedSet<FBoneTransformAnimationAttribute>();

	if (!BoneWeightsMap || !BoneTransforms || BoneWeights.IsEmpty())
	{
		// Nothing describes which bones the mask covers, so the layer is blended whole rather than
		// silently landing on every bone at full strength.
		Transformers::FInterpolate::Apply(
			Evaluator.GetTransformerMap(), Base, Layer, EasedLayerWeight, LayerRef.GetMutable());
		Transformers::FNormalize::Apply(Evaluator.GetTransformerMap(), LayerRef.GetMutable());

		// The root attributes sit outside the declared set the transformers cover, so they take the
		// whole-layer weight here as the bones did.
		BlendRootMotionAttributes(BaseRef, LayerRef, EasedLayerWeight, LayerRef);

		Stack.Push(MoveTemp(LayerRef));
		return;
	}

	// A bone the mask does not mention takes the layer in full, which is what an unmasked blend does.
	BoneWeightsMap->FillWithValue(FFloatAnimationAttribute{ 1.0f });

	// Curves are damped by the mask the same way bones are. Without their own weights the
	// interpolation below falls back to a flat weight of one for everything it was not given, so a
	// layer the mask holds off the body would still put its curves through at full strength.
	if (TBoundValueMap<FFloatAnimationAttribute>* CurveWeightsMap =
			PerValueWeights->GetBoundValueMaps().FindOrAdd<FFloatAnimationAttribute>(
				FAttributeMappingKey::MakeFromTo<FFloatAnimationAttribute>()))
	{
		CurveWeightsMap->FillWithValue(FFloatAnimationAttribute{ 1.0f });

		if (const FTypedSetSchema* CurveSet = NamedSet.FindTypedSet<FFloatAnimationAttribute>())
		{
			for (const TTuple<FName, float>& CurveWeight : CurveWeights)
			{
				const FAttributeSetIndex Index = CurveSet->FindIndex(CurveWeight.Key);
				if (Index.IsValid())
				{
					CurveWeightsMap->SetValue(
						Index, FFloatAnimationAttribute{ FMath::Clamp(CurveWeight.Value, 0.0f, 1.0f) });
				}
			}
		}
	}

	// Custom transform attributes carry their own share of the mask, on the same terms as curves. The
	// map is built whether or not the mask names any of them: a value type the interpolation was given
	// no weights for takes a flat weight of one, which would put them through at full strength while
	// the rest of the layer is still easing in.
	if (TBoundValueMap<FFloatAnimationAttribute>* AttributeWeightsMap =
			PerValueWeights->GetBoundValueMaps().FindOrAdd<FFloatAnimationAttribute>(
				FAttributeMappingKey::MakeFromTo<FTransformAnimationAttribute, FFloatAnimationAttribute>()))
	{
		AttributeWeightsMap->FillWithValue(FFloatAnimationAttribute{ 1.0f });

		if (const FTypedSetSchema* AttributeSet = NamedSet.FindTypedSet<FTransformAnimationAttribute>())
		{
			for (const TTuple<FName, float>& AttributeWeight : AttributeWeights)
			{
				const FAttributeSetIndex Index = AttributeSet->FindIndex(AttributeWeight.Key);
				if (Index.IsValid())
				{
					AttributeWeightsMap->SetValue(
						Index, FFloatAnimationAttribute{ FMath::Clamp(AttributeWeight.Value, 0.0f, 1.0f) });
				}
			}
		}
	}

	const int32 NumBoneValues = BoneWeightsMap->Num();
	TBitArray<> MaskedBones(false, NumBoneValues);

	if (Skeleton)
	{
		const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
		const int32 NumWeights = FMath::Min(BoneWeights.Num(), RefSkeleton.GetNum());
		for (int32 BoneIndex = 0; BoneIndex < NumWeights; ++BoneIndex)
		{
			const FAttributeSetIndex Index = BoneTransforms->FindIndex(RefSkeleton.GetBoneName(BoneIndex));
			if (Index.IsValid())
			{
				BoneWeightsMap->SetValue(Index, FFloatAnimationAttribute{ FMath::Clamp(BoneWeights[BoneIndex], 0.0f, 1.0f) });
				MaskedBones[Index.GetInt()] = true;
			}
		}
	}
	else
	{
		// With no skeleton to match bone names against, the weights are taken to line up with the
		// pose's own bone order. A mask that cannot name its bones still masks rather than dropping
		// out entirely.
		const int32 NumWeights = FMath::Min(BoneWeights.Num(), NumBoneValues);
		for (int32 BoneIndex = 0; BoneIndex < NumWeights; ++BoneIndex)
		{
			BoneWeightsMap->SetValue(
				FAttributeSetIndex(BoneIndex), FFloatAnimationAttribute{ FMath::Clamp(BoneWeights[BoneIndex], 0.0f, 1.0f) });
			MaskedBones[BoneIndex] = true;
		}
	}

	bool bHasUnmaskedBones = MaskedBones.Find(false) != INDEX_NONE;
	if (bHasUnmaskedBones)
	{
		// A bone the weight array does not cover keeps the pose beneath whole and takes the layer on
		// top of it, so its share of the pose beneath is put back after the blend below.
		if (!UnmaskedBaseWeights.IsSet() || &UnmaskedBaseWeights->GetNamedSet() != &NamedSet)
		{
			UnmaskedBaseWeights = FValueBundleHeap(NamedSet);
			UnmaskedBaseWeights->SetValueSpace(FValueSpace(EValueSpaceType::Local));
		}
		else
		{
			UnmaskedBaseWeights->Reset(NamedSet);
		}

		if (TBoundValueMap<FFloatAnimationAttribute>* UnmaskedBonesMap =
				UnmaskedBaseWeights->GetBoundValueMaps().FindOrAdd<FFloatAnimationAttribute>(MappingKey))
		{
			UnmaskedBonesMap->FillWithValue(FFloatAnimationAttribute{ 0.0f });

			for (int32 BoneIndex = 0; BoneIndex < NumBoneValues; ++BoneIndex)
			{
				if (!MaskedBones[BoneIndex])
				{
					UnmaskedBonesMap->SetValue(FAttributeSetIndex(BoneIndex), FFloatAnimationAttribute{ EasedLayerWeight });
				}
			}
		}
		else
		{
			bHasUnmaskedBones = false;
		}
	}

	// An attribute takes the mask weight of the bone it hangs off, which is what a per bone blend
	// does with it. Sequencer's root motion hangs off bone 0, so an upper body mask that drops the
	// root has to leave the root motion beneath it alone rather than blending it in at full strength.
	const float RootBoneWeight = BoneWeights.Num() > 0 ? FMath::Clamp(BoneWeights[0], 0.0f, 1.0f) : 1.0f;

	// Writing into the layer keeps the pose beneath intact for the pass that follows the blend.
	FPoseValueBundleCoWRef& OutputRef = bHasUnmaskedBones ? LayerRef : FindMutableCoWRef(LayerRef, BaseRef);

	// The per-bone weights are the mask alone; the layer's own weight is the scale applied to them,
	// so a masked layer still fades in and out as a whole.
	Transformers::FInterpolate::Apply(
		Evaluator.GetTransformerMap(), Base, Layer, *PerValueWeights, 1.0f, EasedLayerWeight, OutputRef.GetMutable());

	if (bHasUnmaskedBones)
	{
		// An uncovered bone accumulates rather than blends: the pose beneath keeps its full share and
		// the layer is added on top at the layer's weight. An interpolation cannot express that on its
		// own, since it always takes from one side what it gives to the other, so the share the blend
		// above took off the pose beneath is added back here.
		FPoseValueBundle& Output = OutputRef.GetMutable();
		Transformers::FAccumulate::Apply(
			Evaluator.GetTransformerMap(), Output, Base, *UnmaskedBaseWeights, 0.0f, Output);
	}

	Transformers::FNormalize::Apply(Evaluator.GetTransformerMap(), OutputRef.GetMutable());

	// Blend the root attributes at the root bone's share of the mask, overwriting the flat-weight
	// result the interpolation above leaves on them. A mask applies per bone, and the root has to
	// follow the root bone rather than the layer weight alone.
	BlendRootMotionAttributes(BaseRef, LayerRef, RootBoneWeight * EasedLayerWeight, OutputRef);

	Stack.Push(MoveTemp(OutputRef));
}

} // namespace UE::MovieScene

TUniquePtr<UE::UAF::FUAFAnimOp> FMovieSceneSanitizeOpDesc::CreateOp() const
{
	return MakeUnique<UE::MovieScene::FMovieSceneSanitizeWithRootMotionAnimOp>();
}

TUniquePtr<UE::UAF::FUAFAnimOp> FMovieSceneMirrorOpDesc::CreateOp() const
{
	return MakeUnique<UE::UAF::FUAFMirrorAnimOp>();
}

void FMovieSceneMirrorOpDesc::RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const
{
	static_cast<UE::UAF::FUAFMirrorAnimOp&>(Op).SetMirrorDataTable(MirrorDataTable);
}

TUniquePtr<UE::UAF::FUAFAnimOp> FMovieSceneAccumulateOpDesc::CreateOp() const
{
	return MakeUnique<UE::MovieScene::FMovieSceneAccumulateWithRootMotionAnimOp>();
}

void FMovieSceneAccumulateOpDesc::RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const
{
	static_cast<UE::MovieScene::FMovieSceneAccumulateWithRootMotionAnimOp&>(Op).ScaleFactor = Scale.GetValue(Variables);
}

TUniquePtr<UE::UAF::FUAFAnimOp> FMovieSceneApplyAdditiveOpDesc::CreateOp() const
{
	return MakeUnique<UE::MovieScene::FMovieSceneApplyAdditiveWithRootMotionAnimOp>();
}

void FMovieSceneApplyAdditiveOpDesc::RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const
{
	static_cast<UE::MovieScene::FMovieSceneApplyAdditiveWithRootMotionAnimOp&>(Op).AdditiveWeight = Weight.GetValue(Variables);
}

TUniquePtr<UE::UAF::FUAFAnimOp> FMovieSceneBlendTwoPreserveRootMotionOpDesc::CreateOp() const
{
	return MakeUnique<UE::MovieScene::FMovieSceneBlendTwoPreserveRootMotionAnimOp>();
}

void FMovieSceneBlendTwoPreserveRootMotionOpDesc::RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const
{
	static_cast<UE::MovieScene::FMovieSceneBlendTwoPreserveRootMotionAnimOp&>(Op).InterpolationAlpha = Weight.GetValue(Variables);
}

TUniquePtr<UE::UAF::FUAFAnimOp> FMovieSceneBlendTwoPreserveRootMotionCombineDesc::CreateOp() const
{
	return MakeUnique<UE::MovieScene::FMovieSceneBlendTwoPreserveRootMotionAnimOp>();
}

void FMovieSceneBlendTwoPreserveRootMotionCombineDesc::RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const
{
	static_cast<UE::MovieScene::FMovieSceneBlendTwoPreserveRootMotionAnimOp&>(Op).InterpolationAlpha = Weight.GetValue(Variables);
}

UE::UAF::FUAFAnimNodePtr FMovieSceneReferencePoseDesc::CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const
{
	return UE::UAF::MakeAnimNode<UE::MovieScene::FMovieSceneReferencePoseNode>(Context, *this);
}

UE::UAF::FUAFAnimNodePtr FMovieSceneMixerBasePoseDesc::CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const
{
	return UE::UAF::MakeAnimNode<UE::MovieScene::FMovieSceneMixerBasePoseNode>(Context, *this);
}

namespace UE::MovieScene
{

FMovieSceneExternalPoseAnimOp::FMovieSceneExternalPoseAnimOp()
	: UE::UAF::FUAFAnimOp(1, 1)
{
	InitializeAs<FMovieSceneExternalPoseAnimOp>();
}

void FMovieSceneExternalPoseAnimOp::EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator)
{
	using namespace UE::UAF;

	// The placeholder beneath produced an empty bundle that this op stands in for.
	const FPoseValueBundleCoWRef Placeholder = Evaluator.GetEvaluationStack().Pop();

	FPoseValueBundleStack Bundle(Evaluator.GetActiveEvaluationContext().GetNamedSet());

	if (Pose && Pose->LODPose.IsValid())
	{
		// Conversion writes into storage the bundle only has once it has been given a value space,
		// which also has to agree with the incoming pose on being additive. A mesh space additive has
		// to keep saying so: the blend and apply-additive ops take their maths from this.
		const bool bIsAdditive = Pose->LODPose.IsAdditive();
		Bundle.InitPoseWithValueSpace(bIsAdditive && Pose->LODPose.IsMeshSpaceAdditive()
			? FValueSpace(EMixedSpaceFlags::MeshRotation, bIsAdditive)
			: FValueSpace(EValueSpaceType::Local, bIsAdditive));

		FPoseValueBundle& PoseBundle = FPoseValueBundle::From(Bundle);
		ConvertBones(Pose->LODPose, PoseBundle);
		ConvertCurves(Pose->Curves, PoseBundle);
		ConvertAttributes(Pose->Attributes, PoseBundle);
	}
	else if (bAdoptsIncomingPose && !Evaluator.GetEvaluationStack().IsEmpty() && !Evaluator.GetEvaluationStack().Peek()->Get().IsEmpty())
	{
		// References the pose already on the evaluation stack instead of requiring a host to hand one in.
		// It is copy-on-write, so the fork the mixer writes into leaves the original for the layer's blend.
		Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef(*Evaluator.GetEvaluationStack().Peek()));
		return;
	}
	else
	{
		// No pose beneath and nothing handed in, so the mixer layers over a reference pose. Left
		// uninitialised the bundle carries no values at all, which every reader treats as absent
		// rather than as the bind pose.
		Bundle.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));
	}

	Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(Bundle)));
}

FMovieSceneReferencePoseAnimOp::FMovieSceneReferencePoseAnimOp()
	: UE::UAF::FUAFAnimOp(0, 1)
{
	InitializeAs<FMovieSceneReferencePoseAnimOp>();
}

FMovieSceneReferencePoseAnimOp* FMovieSceneReferencePoseAnimOp::Get()
{
	static FMovieSceneReferencePoseAnimOp ReferencePoseOp;
	return &ReferencePoseOp;
}

void FMovieSceneReferencePoseAnimOp::EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator)
{
	using namespace UE::UAF;

	FPoseValueBundleStack Bundle(Evaluator.GetActiveEvaluationContext().GetNamedSet());

	// Initialising into local space seeds every bound value from the set's defaults, which is the
	// reference pose. Left uninitialised the bundle would hold no values at all, and a blend against
	// it takes its empty branch rather than blending against bind pose transforms.
	Bundle.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));

	Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(Bundle)));
}

FMovieSceneReferencePoseNode::FMovieSceneReferencePoseNode(
	UE::UAF::FUAFAnimGraphUpdateContext& Context,
	const FMovieSceneReferencePoseDesc& InDesc)
	: UE::UAF::FUAFAnimNode(Context)
{
	InitializeAs<FMovieSceneReferencePoseNode>(Context);
	SetPostAnimOp(FMovieSceneReferencePoseAnimOp::Get());
}

FMovieSceneMixerBasePoseNode::FMovieSceneMixerBasePoseNode(
	UE::UAF::FUAFAnimGraphUpdateContext& Context,
	const FMovieSceneMixerBasePoseDesc& InDesc)
	: UE::UAF::FUAFModifierAnimNode(Context)
{
	InitializeAs<FMovieSceneMixerBasePoseNode>(Context);

	// Reads as a reference pose until a host supplies its own pose via SetExternalPose.
	InitializeModifier(Context, InDesc);

	ExternalPoseOp.bAdoptsIncomingPose = InDesc.bAdoptsIncomingPose;
	ExternalPoseOp.SetDebugOwner(this);
	SetPostAnimOp(&ExternalPoseOp);
}

void FMovieSceneMixerBasePoseNode::SetExternalPose(const FAnimNextGraphLODPose* InPose)
{
	ExternalPose = InPose;
}

void FMovieSceneMixerBasePoseNode::PreUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context)
{
	UE::UAF::FUAFModifierAnimNode::PreUpdate(Context);

	// The external pose belongs to the host, not to the sequence, so it advances on the clock the
	// graph was running on before the mixer put the sequence's in effect. Without this a still
	// playhead stops the host's animation dead, and playing at rate drags it along.
	if (const FMovieSceneMixerGraphClock* GraphClock = Context.FindScoped<FMovieSceneMixerGraphClock>())
	{
		Context.PushDeltaTime(GraphClock->UpdateDeltaTime);
		bRestoredGraphClock = true;
	}

	// The pointer only survives one evaluation cycle, so this is refreshed rather than set once.
	ExternalPoseOp.Pose = ExternalPose;
}

void FMovieSceneMixerBasePoseNode::PostUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context)
{
	UE::UAF::FUAFModifierAnimNode::PostUpdate(Context);

	if (bRestoredGraphClock)
	{
		Context.PopDeltaTime();
		bRestoredGraphClock = false;
	}
}

void* FMovieSceneMixerBasePoseNode::GetInterface(
	UE::UAF::FUAFAnimNodeInterfaceId Id,
	UE::UAF::FUAFAnimNodeVisitorStack& VisitorStack)
{
	// Answered before delegating so a host can find this node by walking the mixer's tree.
	if (Id == FMovieSceneMixerBasePoseNode::InterfaceId)
	{
		return this;
	}

	return UE::UAF::FUAFModifierAnimNode::GetInterface(Id, VisitorStack);
}

} // namespace UE::MovieScene

UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneBlendOverwriteOpDesc)
UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneMaskedLayerBlendOpDesc)
UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneSanitizeOpDesc)
UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneMirrorOpDesc)
UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneAccumulateOpDesc)
UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneApplyAdditiveOpDesc)
UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneBlendTwoPreserveRootMotionOpDesc)
UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneBlendTwoPreserveRootMotionCombineDesc)
UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneReferencePoseDesc)
UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneMixerBasePoseDesc)
