// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMixerOps/MovieSceneAnimMixerRootMotionOps.h"
#include "AnimMixerDescReconcile.h"

#include "AnimMixerComponentTypes.h"
#include "AnimMixerOps/MovieSceneAnimMixerBlendOps.h"
#include "AlphaBlend.h"
#include "Animation/AnimTypes.h"
#include "Animation/AttributesRuntime.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "Animation/AnimRootMotionProvider.h"
#include "Engine/SkeletalMesh.h"
#include "Math/ScalarRegister.h"
#include "MovieSceneRootMotionSection.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/AnimOps/UAFApplyAdditiveAnimOp.h"
#include "UAF/AnimOps/UAFBlendAccumulateAnimOp.h"
#include "UAF/AnimOps/UAFBlendOverwriteAnimOp.h"
#include "UAF/AnimOps/UAFBlendTwoAnimOp.h"
#include "UAF/AnimOps/UAFNormalizeAnimOp.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneAnimMixerRootMotionOps)

namespace UE::MovieScene::RootMotionOps
{
	using namespace UE::UAF;

	// Reads a named transform attribute off a bundle. Returns false when the pose does not carry it.
	static bool FindTransformAttribute(const FPoseValueBundleCoWRef& Bundle, FName AttributeName, FTransform& OutValue)
	{
		const FNamedSetSchema& NamedSet = Bundle.Get().GetNamedSet();

		const FTypedSetSchema* TypedSet = NamedSet.FindTypedSet<FTransformAnimationAttribute>();
		if (!TypedSet)
		{
			return false;
		}

		const FAttributeSetIndex SetIndex = TypedSet->FindIndex(AttributeName);
		if (!SetIndex.IsValid())
		{
			return false;
		}

		const FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<FTransformAnimationAttribute>();
		const TBoundValueMap<FTransformAnimationAttribute>* Map =
			Bundle.Get().GetBoundValueMaps().Find<FTransformAnimationAttribute>(MappingKey);
		if (!Map)
		{
			return false;
		}

		OutValue = Map->GetValue(SetIndex).Value;
		return true;
	}

	// Looks for a transform attribute wherever it happens to live. A pose that declares the attribute
	// carries it bound; one that picked it up along the way, from a converted keyframe or from an
	// earlier op, carries it unbound. Reading only one of the two silently loses root motion.
	static bool FindTransformAttributeAnywhere(const FPoseValueBundleCoWRef& Bundle, FName AttributeName, FTransform& OutValue)
	{
		// Bound first, which is the order a write takes: it lands on the bound map whenever the bundle
		// has one for the type and only falls through to the unbound values otherwise. Reading in the
		// other order would hand back an unbound copy that the last write never touched.
		if (FindTransformAttribute(Bundle, AttributeName, OutValue))
		{
			return true;
		}

		if (const TUnboundValueMap<FTransformAnimationAttribute>* Unbound =
				Bundle.Get().GetUnboundValueMaps().Find<FTransformAnimationAttribute>())
		{
			if (const FTransformAnimationAttribute* Found = Unbound->Find(AttributeName))
			{
				OutValue = Found->Value;
				return true;
			}
		}

		return false;
	}

	// Writes a named transform attribute, adding it to the bundle's on-demand values when the pose
	// does not already declare it.
	static void SetTransformAttribute(FPoseValueBundleCoWRef& Bundle, FName AttributeName, const FTransform& Value)
	{
		const FNamedSetSchema& NamedSet = Bundle.Get().GetNamedSet();
		{
			if (const FTypedSetSchema* TypedSet = NamedSet.FindTypedSet<FTransformAnimationAttribute>())
			{
				const FAttributeSetIndex SetIndex = TypedSet->FindIndex(AttributeName);
				if (SetIndex.IsValid())
				{
					const FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<FTransformAnimationAttribute>();
					if (TBoundValueMap<FTransformAnimationAttribute>* Map =
							Bundle.GetMutable().GetBoundValueMaps().Find<FTransformAnimationAttribute>(MappingKey))
					{
						Map->SetValue(SetIndex, FTransformAnimationAttribute{ Value });
						return;
					}
				}
			}
		}

		if (TUnboundValueMap<FTransformAnimationAttribute>* Unbound =
				Bundle.GetMutable().GetUnboundValueMaps().FindOrAdd<FTransformAnimationAttribute>())
		{
			// Add leaves an existing entry alone, so writing the same attribute twice would keep the
			// first value and silently drop every later one.
			if (FTransformAnimationAttribute* Existing = Unbound->Find(AttributeName))
			{
				Existing->Value = Value;
			}
			else
			{
				Unbound->Add(AttributeName, FTransformAnimationAttribute{ Value });
			}
		}
	}

	static void SetFloatAttribute(FPoseValueBundleCoWRef& Bundle, FName AttributeName, float Value)
	{
		// Bound first, matching the transform setter. Writing only the unbound values would leave a
		// pose that declares the attribute reading its old one.
		const FNamedSetSchema& NamedSet = Bundle.Get().GetNamedSet();
		if (const FTypedSetSchema* TypedSet = NamedSet.FindTypedSet<FFloatAnimationAttribute>())
		{
			const FAttributeSetIndex SetIndex = TypedSet->FindIndex(AttributeName);
			if (SetIndex.IsValid())
			{
				const FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<FFloatAnimationAttribute>();
				if (TBoundValueMap<FFloatAnimationAttribute>* Map =
						Bundle.GetMutable().GetBoundValueMaps().Find<FFloatAnimationAttribute>(MappingKey))
				{
					Map->SetValue(SetIndex, FFloatAnimationAttribute{ Value });
					return;
				}
			}
		}

		if (TUnboundValueMap<FFloatAnimationAttribute>* Unbound =
				Bundle.GetMutable().GetUnboundValueMaps().FindOrAdd<FFloatAnimationAttribute>())
		{
			if (FFloatAnimationAttribute* Existing = Unbound->Find(AttributeName))
			{
				Existing->Value = Value;
			}
			else
			{
				Unbound->Add(AttributeName, FFloatAnimationAttribute{ Value });
			}
		}
	}

	// Whether a pose declares itself the authority on root motion. Carried as an integer, matching
	// the attribute the evaluation tasks read and write.
	static bool FindAuthoritativeFlag(const FPoseValueBundleCoWRef& Bundle, FName AttributeName)
	{
		if (const TUnboundValueMap<FIntegerAnimationAttribute>* Unbound =
				Bundle.Get().GetUnboundValueMaps().Find<FIntegerAnimationAttribute>())
		{
			// Carrying the attribute at all is the claim. Weighting a contribution scales the integer,
			// so a claim that survived a blend can arrive holding zero and still be a claim.
			return Unbound->Find(AttributeName) != nullptr;
		}

		return false;
	}

	static void SetAuthoritativeFlag(FPoseValueBundleCoWRef& Bundle, FName AttributeName)
	{
		if (TUnboundValueMap<FIntegerAnimationAttribute>* Unbound =
				Bundle.GetMutable().GetUnboundValueMaps().FindOrAdd<FIntegerAnimationAttribute>())
		{
			// Add leaves an existing entry alone, so an attribute already present has to be written
			// through rather than added a second time.
			if (FIntegerAnimationAttribute* Existing = Unbound->Find(AttributeName))
			{
				Existing->Value = 1;
			}
			else
			{
				Unbound->Add(AttributeName, FIntegerAnimationAttribute{ 1 });
			}
		}
	}


	// Takes a named attribute off a pose entirely. A reader distinguishes an absent attribute from one
	// holding an identity or a zero, so clearing a value is not the same as taking it away.
	template<typename ValueType>
	static void RemoveUnboundAttribute(FPoseValueBundleCoWRef& Bundle, FName AttributeName)
	{
		if (TUnboundValueMap<ValueType>* Unbound = Bundle.GetMutable().GetUnboundValueMaps().Find<ValueType>())
		{
			Unbound->Remove(AttributeName);
		}
	}

	// Resolves a skeleton bone index into this pose's bone transform map. Returns false when the
	// bone is not present at the evaluating LOD.
	static bool FindBoneIndex(const FPoseValueBundleCoWRef& Bundle, int32 SkeletonBoneIndex, FAttributeSetIndex& OutIndex)
	{
		const FNamedSetSchema& NamedSet = Bundle.Get().GetNamedSet();

		const FTypedSetSchema* BoneSet = NamedSet.FindTypedSet<FBoneTransformAnimationAttribute>();
		if (!BoneSet)
		{
			return false;
		}

		OutIndex = BoneSet->GetIndex(FAttributeBindingIndex(FSkeletonPoseBoneIndex(SkeletonBoneIndex)));
		return OutIndex.IsValid();
	}

	static FName RootTransformName()
	{
		return FAnimMixerComponentTypes::RootTransformAttributeId.GetName();
	}

	static FName RootTransformWeightName()
	{
		return FAnimMixerComponentTypes::RootTransformWeightAttributeId.GetName();
	}

	static FName RootTransformIsAuthoritativeName()
	{
		return FAnimMixerComponentTypes::RootTransformIsAuthoritativeAttributeId.GetName();
	}

	// The root motion an upstream graph is producing, which Sequencer carries but never authors.
	static FName RootMotionDeltaName()
	{
		return UE::Anim::IAnimRootMotionProvider::AttributeName;
	}

	// Takes the root motion a mixer published back off the pose, so an outer mixer re-extracting from
	// bone 0 does not also find an already-converted root to apply a second time.
	static void RemoveRootMotionAttributes(FPoseValueBundleCoWRef& Bundle)
	{
		// A declared attribute has a slot whether or not anything wrote to it, so there is nothing to
		// take away: the most that can be said there is that it carries nothing and speaks for
		// nothing. One the pose picked up along the way is genuinely removed.
		FTransform Declared;
		if (FindTransformAttribute(Bundle, RootTransformName(), Declared))
		{
			SetTransformAttribute(Bundle, RootTransformName(), FTransform::Identity);
			SetFloatAttribute(Bundle, RootTransformWeightName(), 0.0f);
		}

		RemoveUnboundAttribute<FTransformAnimationAttribute>(Bundle, RootTransformName());
		RemoveUnboundAttribute<FFloatAnimationAttribute>(Bundle, RootTransformWeightName());
		RemoveUnboundAttribute<FIntegerAnimationAttribute>(Bundle, RootTransformIsAuthoritativeName());
	}

	static bool FindFloatAttribute(const FPoseValueBundleCoWRef& Bundle, FName AttributeName, float& OutValue)
	{
		// Bound first, in the order a write takes, matching the transform reader.
		const FNamedSetSchema& NamedSet = Bundle.Get().GetNamedSet();
		if (const FTypedSetSchema* TypedSet = NamedSet.FindTypedSet<FFloatAnimationAttribute>())
		{
			const FAttributeSetIndex SetIndex = TypedSet->FindIndex(AttributeName);
			if (SetIndex.IsValid())
			{
				const FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<FFloatAnimationAttribute>();
				if (const TBoundValueMap<FFloatAnimationAttribute>* Map =
						Bundle.Get().GetBoundValueMaps().Find<FFloatAnimationAttribute>(MappingKey))
				{
					OutValue = Map->GetValue(SetIndex).Value;
					return true;
				}
			}
		}

		if (const TUnboundValueMap<FFloatAnimationAttribute>* Unbound =
				Bundle.Get().GetUnboundValueMaps().Find<FFloatAnimationAttribute>())
		{
			if (const FFloatAnimationAttribute* Found = Unbound->Find(AttributeName))
			{
				OutValue = Found->Value;
				return true;
			}
		}

		return false;
	}

	/**
	 * Sums a weighted contribution onto a running total, where either side may be absent.
	 *
	 * The rotation stays unnormalised until the whole average has been summed. With nothing to
	 * accumulate onto, the contribution taken at its weight is the whole result: summing it onto an
	 * identity would add a rotation that was never there.
	 */
	static FTransform CombineRootTransforms(
		const FTransform& Total,
		bool bHasTotal,
		const FTransform& Added,
		bool bHasAdded,
		float Scale)
	{
		if (!bHasAdded)
		{
			return Total;
		}

		if (!bHasTotal)
		{
			return Added * ScalarRegister(Scale);
		}

		FTransform Out = Total;
		Out.AccumulateWithShortestRotation(Added, ScalarRegister(Scale));
		return Out;
	}
}

namespace UE::MovieScene
{

using namespace UE::MovieScene::RootMotionOps;

//////////////////////////////////////////////////////////////////////////
// Weighted average, carrying the root transform

FMovieSceneBlendOverwriteWithRootMotionAnimOp::FMovieSceneBlendOverwriteWithRootMotionAnimOp()
	: UE::UAF::FUAFAnimOp(1, 1)
{
	InitializeAs<FMovieSceneBlendOverwriteWithRootMotionAnimOp>();
}

void FMovieSceneBlendOverwriteWithRootMotionAnimOp::EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator)
{
	using namespace UE::UAF;

	TUAFStack<FPoseValueBundleCoWRef>& Stack = Evaluator.GetEvaluationStack();

	FTransform Root = FTransform::Identity;
	FTransform Delta = FTransform::Identity;
	float Weight = 0.0f;
	bool bHasRoot = false;
	bool bHasWeight = false;
	bool bHasDelta = false;

	if (const FPoseValueBundleCoWRef* Input = Stack.Peek(0))
	{
		bHasRoot = FindTransformAttributeAnywhere(*Input, RootTransformName(), Root);
		bHasWeight = FindFloatAttribute(*Input, RootTransformWeightName(), Weight);
		bHasDelta = FindTransformAttributeAnywhere(*Input, RootMotionDeltaName(), Delta);
	}

	FUAFBlendOverwriteAnimOp BlendOp;
	BlendOp.SetScaleFactor(ScaleFactor);
	BlendOp.EvaluateValues(Evaluator);

	if (!bHasRoot && !bHasWeight && !bHasDelta)
	{
		return;
	}

	FPoseValueBundleCoWRef* Result = Stack.PeekMutable();
	if (!Result || Result->Get().IsEmpty())
	{
		return;
	}

	if (bHasRoot)
	{
		SetTransformAttribute(*Result, RootTransformName(), Root * ScalarRegister(ScaleFactor));
	}

	if (bHasWeight)
	{
		SetFloatAttribute(*Result, RootTransformWeightName(), Weight * ScaleFactor);
	}

	if (bHasDelta)
	{
		// The delta is this contribution's share of the average like everything else in the pose, and
		// it stays unnormalised until the run is closed.
		SetTransformAttribute(*Result, RootMotionDeltaName(), Delta * ScalarRegister(ScaleFactor));
	}
}

FMovieSceneAccumulateWithRootMotionAnimOp::FMovieSceneAccumulateWithRootMotionAnimOp()
	: UE::UAF::FUAFAnimOp(2, 1)
{
	InitializeAs<FMovieSceneAccumulateWithRootMotionAnimOp>();
}

void FMovieSceneAccumulateWithRootMotionAnimOp::EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator)
{
	using namespace UE::UAF;

	TUAFStack<FPoseValueBundleCoWRef>& Stack = Evaluator.GetEvaluationStack();

	// The running total evaluates first, so it sits beneath the contribution being added. That is the
	// order a task program produces, and a wrapped task that reads the pose beneath it, as Control
	// Rig does, only sees the total because of it.
	//
	// FUAFBlendAccumulateAnimOp computes Top + Beneath * ScaleFactor, so it weights the lower of its
	// two operands. Here that is the total, which must stay unscaled, so the two are swapped before
	// handing over and the contribution is the one that takes the weight.
	{
		FPoseValueBundleCoWRef Added = Stack.Pop();
		FPoseValueBundleCoWRef Total = Stack.Pop();
		Stack.Push(MoveTemp(Added));
		Stack.Push(MoveTemp(Total));
	}

	FTransform TotalRoot = FTransform::Identity;
	FTransform AddedRoot = FTransform::Identity;
	float TotalWeight = 0.0f;
	float AddedWeight = 0.0f;
	bool bHasTotalRoot = false;
	bool bHasAddedRoot = false;
	bool bHasTotalWeight = false;
	bool bHasAddedWeight = false;

	// The locomotion delta an upstream graph produced, which the mixer carries but never authors. The
	// stock accumulate substitutes an identity for whichever side lacks it, so a delta present on one
	// side only would gain a rotation and a scale it never had. It is restored by hand below instead.
	FTransform TotalDelta = FTransform::Identity;
	FTransform AddedDelta = FTransform::Identity;
	bool bHasTotalDelta = false;
	bool bHasAddedDelta = false;

	if (const FPoseValueBundleCoWRef* Total = Stack.Peek(0))
	{
		bHasTotalRoot = FindTransformAttributeAnywhere(*Total, RootTransformName(), TotalRoot);
		bHasTotalWeight = FindFloatAttribute(*Total, RootTransformWeightName(), TotalWeight);
		bHasTotalDelta = FindTransformAttributeAnywhere(*Total, RootMotionDeltaName(), TotalDelta);
	}

	if (const FPoseValueBundleCoWRef* Added = Stack.Peek(1))
	{
		bHasAddedRoot = FindTransformAttributeAnywhere(*Added, RootTransformName(), AddedRoot);
		bHasAddedWeight = FindFloatAttribute(*Added, RootTransformWeightName(), AddedWeight);
		bHasAddedDelta = FindTransformAttributeAnywhere(*Added, RootMotionDeltaName(), AddedDelta);
	}

	FUAFBlendAccumulateAnimOp BlendOp;
	BlendOp.SetScaleFactor(ScaleFactor);
	BlendOp.EvaluateValues(Evaluator);

	const bool bAnyRoot = bHasTotalRoot || bHasAddedRoot;
	const bool bAnyWeight = bHasTotalWeight || bHasAddedWeight;
	const bool bAnyDelta = bHasTotalDelta || bHasAddedDelta;

	FPoseValueBundleCoWRef* Result = Stack.PeekMutable();
	if (!Result || Result->Get().IsEmpty())
	{
		return;
	}

	// The stock accumulate substitutes an identity for a side that has no delta, which turns two
	// poses carrying none into a result that carries one. Nothing upstream authored it, so a
	// consumer would be moved by motion the sequence never produced.
	if (!bAnyDelta)
	{
		RemoveUnboundAttribute<FTransformAnimationAttribute>(*Result, RootMotionDeltaName());
	}

	if (!bAnyRoot && !bAnyWeight && !bAnyDelta)
	{
		return;
	}

	if (bAnyRoot)
	{
		SetTransformAttribute(
			*Result,
			RootTransformName(),
			CombineRootTransforms(TotalRoot, bHasTotalRoot, AddedRoot, bHasAddedRoot, ScaleFactor));
	}

	if (bAnyWeight)
	{
		SetFloatAttribute(*Result, RootTransformWeightName(), TotalWeight + AddedWeight * ScaleFactor);
	}

	if (bAnyDelta)
	{
		SetTransformAttribute(
			*Result,
			RootMotionDeltaName(),
			CombineRootTransforms(TotalDelta, bHasTotalDelta, AddedDelta, bHasAddedDelta, ScaleFactor));
	}
}

FMovieSceneApplyAdditiveWithRootMotionAnimOp::FMovieSceneApplyAdditiveWithRootMotionAnimOp()
	: UE::UAF::FUAFAnimOp(2, 1)
{
	InitializeAs<FMovieSceneApplyAdditiveWithRootMotionAnimOp>();
}

void FMovieSceneApplyAdditiveWithRootMotionAnimOp::EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator)
{
	using namespace UE::UAF;

	TUAFStack<FPoseValueBundleCoWRef>& Stack = Evaluator.GetEvaluationStack();

	// The additive layer sits on top of the pose it is applied to, which is the order the policy
	// emits and the same order the task form pops its two keyframes in.
	const FPoseValueBundleCoWRef& AdditiveInput = *Stack.Peek(0);
	const FPoseValueBundleCoWRef& BaseInput = *Stack.Peek(1);

	FTransform AdditiveRoot = FTransform::Identity;
	FTransform BaseRoot = FTransform::Identity;
	float AdditiveWeightAttribute = 0.0f;
	float BaseWeight = 0.0f;

	const bool bHasAdditiveRoot = FindTransformAttributeAnywhere(AdditiveInput, RootTransformName(), AdditiveRoot);
	const bool bHasAdditiveWeight = FindFloatAttribute(AdditiveInput, RootTransformWeightName(), AdditiveWeightAttribute);
	const bool bHasBaseRoot = FindTransformAttributeAnywhere(BaseInput, RootTransformName(), BaseRoot);
	const bool bHasBaseWeight = FindFloatAttribute(BaseInput, RootTransformWeightName(), BaseWeight);

	// A weight outside the range would extrapolate the pose rather than pin it at either end.
	const float ClampedWeight = FMath::Clamp(AdditiveWeight, 0.0f, 1.0f);

	// Drop an empty layer and leave the pose beneath as the result. Both the task and the stock op
	// hand the pose beneath back untouched for that, and a leaf that produced nothing this frame is
	// an ordinary thing rather than a broken arrangement.
	if (AdditiveInput.Get().IsEmpty())
	{
		FPoseValueBundleCoWRef Consumed = Stack.Pop();
		return;
	}

	// A layer that is not actually additive is not something to apply. The task form contributes a
	// reference pose there rather than the pose beneath, so the layer reads as absent instead of as
	// a second copy of what it was meant to modify.
	if (!AdditiveInput.Get().IsAdditive())
	{
		// Both declared inputs are still consumed, or everything after this reads a stack a pose too
		// deep.
		FPoseValueBundleCoWRef ConsumedAdditive = Stack.Pop();
		FPoseValueBundleCoWRef ConsumedBase = Stack.Pop();

		FMovieSceneReferencePoseAnimOp::Get()->EvaluateValues(Evaluator);
		return;
	}

	FUAFApplyAdditiveAnimOp AdditiveOp;
	AdditiveOp.SetAdditiveWeight(ClampedWeight);
	AdditiveOp.EvaluateValues(Evaluator);

	// A weight of zero leaves the pose beneath exactly as it arrived, so its root is already right.
	if (!FAnimWeight::IsRelevant(ClampedWeight))
	{
		return;
	}

	const bool bAnyRoot = bHasAdditiveRoot || bHasBaseRoot;
	const bool bAnyWeight = bHasAdditiveWeight || bHasBaseWeight;
	if (!bAnyRoot && !bAnyWeight)
	{
		return;
	}

	FPoseValueBundleCoWRef* Result = Stack.PeekMutable();
	if (!Result || Result->Get().IsEmpty())
	{
		return;
	}

	if (bAnyRoot)
	{
		// The additive's root is summed onto the base by weight, the same component-wise accumulation
		// every other value in the pose gets, rather than composed onto it.
		FTransform Combined =
			CombineRootTransforms(BaseRoot, bHasBaseRoot, AdditiveRoot, bHasAdditiveRoot, ClampedWeight);

		// Nothing sanitizes the additive path, so the summed rotation becomes a rotation here rather
		// than reaching a consumer with a length that would scale everything it touches.
		Combined.NormalizeRotation();

		SetTransformAttribute(*Result, RootTransformName(), Combined);
	}

	if (bAnyWeight)
	{
		SetFloatAttribute(*Result, RootTransformWeightName(), BaseWeight + AdditiveWeightAttribute * ClampedWeight);
	}
}

FMovieSceneSanitizeWithRootMotionAnimOp::FMovieSceneSanitizeWithRootMotionAnimOp()
	: UE::UAF::FUAFAnimOp(1, 1)
{
	InitializeAs<FMovieSceneSanitizeWithRootMotionAnimOp>();
}

void FMovieSceneSanitizeWithRootMotionAnimOp::EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator)
{
	using namespace UE::UAF;

	FUAFNormalizeAnimOp NormalizeOp;
	NormalizeOp.EvaluateValues(Evaluator);

	FPoseValueBundleCoWRef* Result = Evaluator.GetEvaluationStack().PeekMutable();
	if (!Result || Result->Get().IsEmpty())
	{
		return;
	}

	// The accumulate summed rotations as four numbers, so this is where each result becomes a
	// rotation again. The delta is accumulated the same way as the root and needs the same treatment.
	FTransform Root;
	if (FindTransformAttributeAnywhere(*Result, RootTransformName(), Root))
	{
		Root.NormalizeRotation();
		SetTransformAttribute(*Result, RootTransformName(), Root);
	}

	FTransform Delta;
	if (FindTransformAttributeAnywhere(*Result, RootMotionDeltaName(), Delta))
	{
		Delta.NormalizeRotation();
		SetTransformAttribute(*Result, RootMotionDeltaName(), Delta);
	}
}

//////////////////////////////////////////////////////////////////////////
// Extract

FMovieSceneExtractRootMotionAnimOp::FMovieSceneExtractRootMotionAnimOp()
	: UE::UAF::FUAFAnimOp(1, 1)
{
	InitializeAs<FMovieSceneExtractRootMotionAnimOp>();
}

void FMovieSceneExtractRootMotionAnimOp::EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator)
{
	using namespace UE::UAF;

	FPoseValueBundleCoWRef* Bundle = Evaluator.GetEvaluationStack().PeekMutable();
	if (!Bundle || Bundle->Get().IsEmpty())
	{
		return;
	}

	FAttributeSetIndex RootIndex;
	if (!FindBoneIndex(*Bundle, 0, RootIndex))
	{
		return;
	}

	TBoundValueMap<FBoneTransformAnimationAttribute>* Bones = Bundle->GetMutable().FindBoneTransforms();
	if (!Bones)
	{
		return;
	}

	// The bone the motion is read from. Asking for a child and finding none leaves this at the root,
	// so a rig whose child is absent at this LOD or simply is not animated still drives the actor.
	//
	// Everything here counts in skeleton bones, which is what the pose resolves its own bones by. A
	// mesh built against a subset of its skeleton numbers its bones differently, so reading the
	// hierarchy off the mesh would name one bone and fetch another.
	const USkeleton* Skeleton = Evaluator.GetActiveEvaluationContext().GetSkeleton();
	int32 SourceSkeletonIndex = 0;
	FAttributeSetIndex SourceIndex = RootIndex;

	if (Source == EMovieSceneRootMotionSource::FirstAnimatedChild && Skeleton)
	{
		const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
		const int32 NumBones = RefSkeleton.GetNum();

		for (int32 BoneIndex = 1; BoneIndex < NumBones; ++BoneIndex)
		{
			FAttributeSetIndex CandidateIndex;
			if (!FindBoneIndex(*Bundle, BoneIndex, CandidateIndex))
			{
				continue;
			}

			// Whichever bone the pose hands this one its parent through, which is the root itself once
			// everything between the two has been stripped at this level of detail. Testing the
			// skeleton's own parent instead would miss a bone the pose has made a child of the root.
			int32 ParentIndex = RefSkeleton.GetParentIndex(BoneIndex);
			FAttributeSetIndex ParentBoneIndex;
			while (ParentIndex > 0 && !FindBoneIndex(*Bundle, ParentIndex, ParentBoneIndex))
			{
				ParentIndex = RefSkeleton.GetParentIndex(ParentIndex);
			}

			if (ParentIndex != 0)
			{
				continue;
			}

			// Against zero rather than against the rest pose, matching the task the other backend
			// runs. A bone offset from its parent therefore reads as animated at rest, so on most
			// skeletons the first child of the root is the one taken. Changing it here alone would
			// put the two backends on different bones.
			if (!Bones->GetValue(CandidateIndex).Value.GetTranslation().IsNearlyZero())
			{
				SourceSkeletonIndex = BoneIndex;
				SourceIndex = CandidateIndex;
				break;
			}
		}
	}

	const FTransform SourceTransform = Bones->GetValue(SourceIndex).Value;

	FTransform Extracted;
	if (SourceSkeletonIndex != 0)
	{
		// A child bone carries the skeleton's own shape as well as the locomotion, so only its
		// difference from the rest pose is motion. The rest pose goes back onto the bone, which is
		// what keeps the body its authored shape once the motion has been taken out of it.
		const FTransform RefTransform = Skeleton->GetReferenceSkeleton().GetRefBonePose()[SourceSkeletonIndex];

		Extracted = RefTransform.Inverse() * SourceTransform;

		// Keep only yaw. The child's pitch and roll belong to the rendered pose, not to the actor.
		FQuat Swing, Twist;
		Extracted.GetRotation().ToSwingTwist(FVector::UpVector, Swing, Twist);
		Extracted.SetRotation(Twist);

		Bones->SetValue(SourceIndex, FBoneTransformAnimationAttribute{ RefTransform });
	}
	else
	{
		Extracted = SourceTransform;
		Bones->SetValue(SourceIndex, FBoneTransformAnimationAttribute{ FTransform::Identity });
	}

	SetTransformAttribute(*Bundle, RootTransformName(), Extracted);
	SetFloatAttribute(*Bundle, RootTransformWeightName(), 1.0f);
}

//////////////////////////////////////////////////////////////////////////
// Convert to world space

FMovieSceneConvertRootMotionToWorldSpaceAnimOp::FMovieSceneConvertRootMotionToWorldSpaceAnimOp()
	: UE::UAF::FUAFAnimOp(1, 1)
{
	InitializeAs<FMovieSceneConvertRootMotionToWorldSpaceAnimOp>();
}

void FMovieSceneConvertRootMotionToWorldSpaceAnimOp::EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator)
{
	using namespace UE::UAF;

	// Default so early-return paths leave a deterministic value.
	if (CaptureAnimSpaceRoot.IsValid())
	{
		*CaptureAnimSpaceRoot = FTransform::Identity;
	}
	if (CaptureAnimSpaceAccumulated.IsValid())
	{
		*CaptureAnimSpaceAccumulated = FTransform::Identity;
	}

	FPoseValueBundleCoWRef* Bundle = Evaluator.GetEvaluationStack().PeekMutable();
	if (!Bundle || Bundle->Get().IsEmpty())
	{
		return;
	}

	FTransform Value = FTransform::Identity;
	if (!FindTransformAttributeAnywhere(*Bundle, RootTransformName(), Value))
	{
		return;
	}

	TSharedPtr<FMovieSceneMixerRootMotionComponentData> RootMotionData = WeakRootMotionData.Pin();

	FTransform RelativeTransform = EnumHasAnyFlags(Conversions, ESpaceConversions::RootTransformOverride)
		? RootTransform
		: Value;

	// Offsets rotate the section-local delta around RootOffsetOrigin, then the result is anchored
	// back through AnimSpaceAccumulatedTransform. BoneMatch post-multiplies to map the rotated
	// trajectory into the matched frame.
	FTransform Delta = RelativeTransform * InitialAnimRootTransform.Inverse();

	if (EnumHasAnyFlags(Conversions, ESpaceConversions::RootTransformOffset))
	{
		Delta *= FTransform(-RootOffsetOrigin);
		Delta = Delta * RootTransform;
		Delta *= FTransform(RootOffsetOrigin);
	}

	RelativeTransform = Delta * AnimSpaceAccumulatedTransform;

	if (EnumHasAnyFlags(Conversions, ESpaceConversions::BoneMatchOffset))
	{
		RelativeTransform = RelativeTransform * BoneMatchTransform;
	}

	if (CaptureAnimSpaceRoot.IsValid())
	{
		*CaptureAnimSpaceRoot = RelativeTransform;
	}
	if (CaptureAnimSpaceAccumulated.IsValid())
	{
		*CaptureAnimSpaceAccumulated = AnimSpaceAccumulatedTransform;
	}
	if (CaptureRootMotion.IsValid())
	{
		*CaptureRootMotion = FAnimNextConvertRootMotionToWorldSpaceTask::MakeRootMotionCapture(
			Conversions, BoneMatchTransform, TransformOrigin, RootMotionData.Get());
	}

	FMovieSceneMixerRootTransformSteps Steps{ RelativeTransform };
	FAnimNextConvertRootMotionToWorldSpaceTask::VisitWorldSpaceConversion(Conversions, TransformOrigin, RootMotionData.Get(), Steps);

	RelativeTransform.NormalizeRotation();
	SetTransformAttribute(*Bundle, RootTransformName(), RelativeTransform);
}

//////////////////////////////////////////////////////////////////////////
// Store

FMovieSceneStoreRootTransformAnimOp::FMovieSceneStoreRootTransformAnimOp()
	: UE::UAF::FUAFAnimOp(1, 1)
{
	InitializeAs<FMovieSceneStoreRootTransformAnimOp>();
}

void FMovieSceneStoreRootTransformAnimOp::EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator)
{
	using namespace UE::UAF;

	FPoseValueBundleCoWRef* Bundle = Evaluator.GetEvaluationStack().PeekMutable();
	if (!Bundle || Bundle->Get().IsEmpty())
	{
		return;
	}

	TSharedPtr<FMovieSceneMixerRootMotionComponentData> RootMotionData = WeakRootMotionData.Pin();
	if (!RootMotionData.IsValid())
	{
		return;
	}

	FTransform Value = FTransform::Identity;
	if (!FindTransformAttributeAnywhere(*Bundle, RootTransformName(), Value))
	{
		return;
	}

	const FTransform ComponentSpace = RootMotionData->ConvertWorldSpaceRootToComponentSpace(Value);

	const EMovieSceneRootMotionDestination Destination = bForceRootBoneDestination
		? EMovieSceneRootMotionDestination::RootBone
		: RootMotionData->RootDestination;

	if (Destination == EMovieSceneRootMotionDestination::RootBone)
	{
		FAttributeSetIndex RootIndex;
		TBoundValueMap<FBoneTransformAnimationAttribute>* Bones = Bundle->GetMutable().FindBoneTransforms();
		if (Bones && FindBoneIndex(*Bundle, 0, RootIndex))
		{
			Bones->SetValue(RootIndex, FBoneTransformAnimationAttribute{ ComponentSpace });

			if (bForceRootBoneDestination)
			{
				// The motion now lives on the bone, so the attributes come off. Without a bone to put
				// it on there is nowhere for it to have landed, and it stays for an outer mixer.
				RemoveRootMotionAttributes(*Bundle);
			}
		}
	}
	else if (Destination == EMovieSceneRootMotionDestination::Discard)
	{
		FAttributeSetIndex RootIndex;
		TBoundValueMap<FBoneTransformAnimationAttribute>* Bones = Bundle->GetMutable().FindBoneTransforms();
		if (Bones && FindBoneIndex(*Bundle, 0, RootIndex))
		{
			Bones->SetValue(RootIndex, FBoneTransformAnimationAttribute{ FTransform::Identity });
		}
	}
	else
	{
		// Sequencer's authority over the root, which decides how much of the incoming locomotion
		// delta survives. A pose that carries no weight is Sequencer's outright.
		float TransformWeight = 1.0f;
		FindFloatAttribute(*Bundle, RootTransformWeightName(), TransformWeight);

		FTransform RootMotionDelta;
		if (FindTransformAttributeAnywhere(*Bundle, RootMotionDeltaName(), RootMotionDelta))
		{
			RootMotionData->BlendIntoRootMotionDelta(ComponentSpace, TransformWeight, RootMotionDelta);
			SetTransformAttribute(*Bundle, RootMotionDeltaName(), RootMotionDelta);
		}

		RootMotionData->ApplyRootTransformToTarget(ComponentSpace, Destination);
	}
}

//////////////////////////////////////////////////////////////////////////
// Set attribute

FMovieSceneSetRootTransformAttributeAnimOp::FMovieSceneSetRootTransformAttributeAnimOp()
	: UE::UAF::FUAFAnimOp(1, 1)
{
	InitializeAs<FMovieSceneSetRootTransformAttributeAnimOp>();
}

void FMovieSceneSetRootTransformAttributeAnimOp::EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator)
{
	using namespace UE::UAF;

	FPoseValueBundleCoWRef* Bundle = Evaluator.GetEvaluationStack().PeekMutable();
	if (!Bundle || Bundle->Get().IsEmpty())
	{
		return;
	}

	SetTransformAttribute(*Bundle, RootTransformName(), Transform);
}

//////////////////////////////////////////////////////////////////////////
// Bake to bone

FMovieSceneBakeRootAttributeToBoneAnimOp::FMovieSceneBakeRootAttributeToBoneAnimOp()
	: UE::UAF::FUAFAnimOp(1, 1)
{
	InitializeAs<FMovieSceneBakeRootAttributeToBoneAnimOp>();
}

void FMovieSceneBakeRootAttributeToBoneAnimOp::EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator)
{
	using namespace UE::UAF;

	FPoseValueBundleCoWRef* Bundle = Evaluator.GetEvaluationStack().PeekMutable();
	if (!Bundle || Bundle->Get().IsEmpty())
	{
		return;
	}

	FTransform Value = FTransform::Identity;
	if (!FindTransformAttributeAnywhere(*Bundle, RootTransformName(), Value))
	{
		return;
	}

	if (TSharedPtr<FMovieSceneMixerRootMotionComponentData> RootMotionData = WeakRootMotionData.Pin())
	{
		Value = RootMotionData->ConvertWorldSpaceRootToComponentSpace(Value);
	}

	FAttributeSetIndex RootIndex;
	TBoundValueMap<FBoneTransformAnimationAttribute>* Bones = Bundle->GetMutable().FindBoneTransforms();
	if (Bones && FindBoneIndex(*Bundle, 0, RootIndex))
	{
		Bones->SetValue(RootIndex, FBoneTransformAnimationAttribute{ Value });
	}
}

void BlendRootMotionAttributes(
	const UE::UAF::FPoseValueBundleCoWRef& Base,
	const UE::UAF::FPoseValueBundleCoWRef& Layer,
	float Alpha,
	UE::UAF::FPoseValueBundleCoWRef& Output)
{
	FTransform BaseRoot;
	FTransform LayerRoot;
	const bool bHasBaseRoot = FindTransformAttributeAnywhere(Base, RootTransformName(), BaseRoot);
	const bool bHasLayerRoot = FindTransformAttributeAnywhere(Layer, RootTransformName(), LayerRoot);

	// A layer with no root of its own leaves the root beneath alone. Blending it towards identity
	// would throw away root motion the pose beneath legitimately carries, which is the case the
	// two-input blend preserves as well.
	if (bHasBaseRoot && !bHasLayerRoot)
	{
		SetTransformAttribute(Output, RootTransformName(), BaseRoot);
	}
	else if (bHasBaseRoot || bHasLayerRoot)
	{
		FTransform Blended;
		Blended.Blend(
			bHasBaseRoot ? BaseRoot : FTransform::Identity,
			LayerRoot,
			Alpha);

		SetTransformAttribute(Output, RootTransformName(), Blended);
	}

	FTransform BaseDelta;
	FTransform LayerDelta;
	const bool bHasBaseDelta = FindTransformAttributeAnywhere(Base, RootMotionDeltaName(), BaseDelta);
	const bool bHasLayerDelta = FindTransformAttributeAnywhere(Layer, RootMotionDeltaName(), LayerDelta);

	// Sequencer never writes the delta itself, so one that exists on only one side is carried rather
	// than blended against a missing counterpart.
	if (bHasBaseDelta && bHasLayerDelta)
	{
		FTransform BlendedDelta;
		BlendedDelta.Blend(BaseDelta, LayerDelta, Alpha);
		SetTransformAttribute(Output, RootMotionDeltaName(), BlendedDelta);
	}
	else if (bHasBaseDelta)
	{
		SetTransformAttribute(Output, RootMotionDeltaName(), BaseDelta);
	}
	else if (bHasLayerDelta)
	{
		SetTransformAttribute(Output, RootMotionDeltaName(), LayerDelta);
	}
}

//////////////////////////////////////////////////////////////////////////
// Set root bone

FMovieSceneSetRootBoneAnimOp::FMovieSceneSetRootBoneAnimOp()
	: UE::UAF::FUAFAnimOp(1, 1)
{
	InitializeAs<FMovieSceneSetRootBoneAnimOp>();
}

void FMovieSceneSetRootBoneAnimOp::EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator)
{
	using namespace UE::UAF;

	FPoseValueBundleCoWRef* Bundle = Evaluator.GetEvaluationStack().PeekMutable();
	if (!Bundle || Bundle->Get().IsEmpty())
	{
		return;
	}

	FAttributeSetIndex RootIndex;
	TBoundValueMap<FBoneTransformAnimationAttribute>* Bones = Bundle->GetMutable().FindBoneTransforms();
	if (Bones && FindBoneIndex(*Bundle, 0, RootIndex))
	{
		Bones->SetValue(RootIndex, FBoneTransformAnimationAttribute{ RootTransform });
	}

	if (bRootMotionIsAuthoritative)
	{
		SetAuthoritativeFlag(*Bundle, RootTransformIsAuthoritativeName());
	}
}

//////////////////////////////////////////////////////////////////////////
// Legacy root motion override

FMovieSceneApplyRootMotionOverrideAnimOp::FMovieSceneApplyRootMotionOverrideAnimOp()
	: UE::UAF::FUAFAnimOp(1, 1)
{
	InitializeAs<FMovieSceneApplyRootMotionOverrideAnimOp>();
}

void FMovieSceneApplyRootMotionOverrideAnimOp::EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator)
{
	using namespace UE::UAF;

	FPoseValueBundleCoWRef* Bundle = Evaluator.GetEvaluationStack().PeekMutable();
	if (!Bundle || Bundle->Get().IsEmpty())
	{
		return;
	}

	FAttributeSetIndex RootIndex;
	TBoundValueMap<FBoneTransformAnimationAttribute>* Bones = Bundle->GetMutable().FindBoneTransforms();

	// An LOD that excludes the root bone still gets the attributes; only the bone writes are skipped.
	const bool bHasRootBone = Bones && FindBoneIndex(*Bundle, 0, RootIndex);

	FTransform RootTransform = RootMotion;

	if (bBlendFirstChildOfRoot)
	{
		if (ChildBoneIndex == INDEX_NONE)
		{
			return;
		}

		FAttributeSetIndex ChildIndex;
		if (Bones && FindBoneIndex(*Bundle, ChildBoneIndex, ChildIndex))
		{
			Bones->SetValue(ChildIndex, FBoneTransformAnimationAttribute{ RootMotion });
		}

		// What gets published here is the root bone's own animated value, so without that bone there
		// is nothing to publish.
		if (!bHasRootBone)
		{
			return;
		}

		RootTransform = Bones->GetValue(RootIndex).Value;
	}

	SetTransformAttribute(*Bundle, RootTransformName(), RootTransform);
	SetFloatAttribute(*Bundle, RootTransformWeightName(), 1.0f);

	if (bHasRootBone)
	{
		Bones->SetValue(RootIndex, FBoneTransformAnimationAttribute{ FTransform::Identity });
	}
}

//////////////////////////////////////////////////////////////////////////
// Blend preserving root motion

FMovieSceneBlendTwoPreserveRootMotionAnimOp::FMovieSceneBlendTwoPreserveRootMotionAnimOp()
	: UE::UAF::FUAFAnimOp(2, 1)
{
	InitializeAs<FMovieSceneBlendTwoPreserveRootMotionAnimOp>();
}

void FMovieSceneBlendTwoPreserveRootMotionAnimOp::EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator)
{
	using namespace UE::UAF;

	TUAFStack<FPoseValueBundleCoWRef>& Stack = Evaluator.GetEvaluationStack();
	if (Stack.Num() < 2)
	{
		return;
	}

	const FPoseValueBundleCoWRef* SideA = Stack.Peek(0);
	const FPoseValueBundleCoWRef* SideB = Stack.Peek(1);
	if (!SideA || !SideB)
	{
		return;
	}

	FTransform RootA;
	FTransform RootB;
	const bool bHasRootA = FindTransformAttributeAnywhere(*SideA, RootTransformName(), RootA);
	const bool bHasRootB = FindTransformAttributeAnywhere(*SideB, RootTransformName(), RootB);

	FTransform DeltaA;
	FTransform DeltaB;
	const bool bHasDeltaA = FindTransformAttributeAnywhere(*SideA, RootMotionDeltaName(), DeltaA);
	const bool bHasDeltaB = FindTransformAttributeAnywhere(*SideB, RootMotionDeltaName(), DeltaB);

	const bool bAuthoritativeA = FindAuthoritativeFlag(*SideA, RootTransformIsAuthoritativeName());
	const bool bAuthoritativeB = FindAuthoritativeFlag(*SideB, RootTransformIsAuthoritativeName());

	// A carries when it speaks for the root or when B has none, which would otherwise drag it toward
	// identity. B carries only when it speaks for the root. The two sides are deliberately not
	// symmetric, matching FAnimNextBlendTwoKeyframesPreserveRootMotionTask, which the other backend
	// runs over the same arrangement.
	const bool bPreserveA = (bHasRootA && bAuthoritativeA && !bAuthoritativeB) || (bHasRootA && !bHasRootB);
	const bool bPreserveB = bHasRootB && bAuthoritativeB && !bAuthoritativeA;

	// Sequencer's root attributes are carried outside the pose's declared attribute set, and a blend
	// only interpolates what the set declares, so blending them is done here or not at all. Without
	// this one side simply survives, which reads as the root snapping between contributors.
	TOptional<FTransform> OverrideRoot;
	if (bPreserveA)
	{
		OverrideRoot = RootA;
	}
	else if (bPreserveB)
	{
		OverrideRoot = RootB;
	}
	else if (bHasRootA || bHasRootB)
	{
		const FTransform FromB = bHasRootB ? RootB : FTransform::Identity;
		const FTransform FromA = bHasRootA ? RootA : FTransform::Identity;

		FTransform Blended;
		Blended.Blend(FromB, FromA, InterpolationAlpha);
		OverrideRoot = Blended;
	}

	// Sequencer never writes the delta itself, so one that exists on only one side is carried rather
	// than blended against a missing counterpart.
	TOptional<FTransform> OverrideDelta;
	if (!bHasDeltaA && bHasDeltaB)
	{
		OverrideDelta = DeltaB;
	}

	const bool bAnyAuthoritative = bAuthoritativeA || bAuthoritativeB;

	FUAFBlendTwoAnimOp BlendOp;
	BlendOp.SetInterpolationAlpha(InterpolationAlpha);

	// The weight arriving here is already the mixer's resolved blend weight, easing curves and all.
	// The op's default is to shape whatever alpha it is given, which would apply a second curve.
	BlendOp.SetBlendOption(EAlphaBlendOption::Linear);

	BlendOp.EvaluateValues(Evaluator);

	if (!OverrideRoot.IsSet() && !OverrideDelta.IsSet() && !bAnyAuthoritative)
	{
		return;
	}

	FPoseValueBundleCoWRef* Result = Stack.PeekMutable();
	if (!Result || Result->Get().IsEmpty())
	{
		return;
	}

	if (OverrideRoot.IsSet())
	{
		SetTransformAttribute(*Result, RootTransformName(), OverrideRoot.GetValue());
	}

	if (OverrideDelta.IsSet())
	{
		SetTransformAttribute(*Result, RootMotionDeltaName(), OverrideDelta.GetValue());
	}

	if (bAnyAuthoritative)
	{
		SetAuthoritativeFlag(*Result, RootTransformIsAuthoritativeName());
	}
}

} // namespace UE::MovieScene

//////////////////////////////////////////////////////////////////////////
// Descriptions

TUniquePtr<UE::UAF::FUAFAnimOp> FMovieSceneExtractRootMotionOpDesc::CreateOp() const
{
	return MakeUnique<UE::MovieScene::FMovieSceneExtractRootMotionAnimOp>();
}

void FMovieSceneExtractRootMotionOpDesc::RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const
{
	static_cast<UE::MovieScene::FMovieSceneExtractRootMotionAnimOp&>(Op).Source = Source;
}

TUniquePtr<UE::UAF::FUAFAnimOp> FMovieSceneConvertRootMotionToWorldSpaceOpDesc::CreateOp() const
{
	return MakeUnique<UE::MovieScene::FMovieSceneConvertRootMotionToWorldSpaceAnimOp>();
}

void FMovieSceneConvertRootMotionToWorldSpaceOpDesc::RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const
{
	UE::MovieScene::FMovieSceneConvertRootMotionToWorldSpaceAnimOp& ConvertOp =
		static_cast<UE::MovieScene::FMovieSceneConvertRootMotionToWorldSpaceAnimOp&>(Op);

	ConvertOp.WeakRootMotionData = Settings.WeakRootMotionData;
	ConvertOp.RootTransform = Settings.RootTransform;
	ConvertOp.TransformOrigin = Settings.TransformOrigin;
	ConvertOp.RootOffsetOrigin = Settings.RootOffsetOrigin;
	ConvertOp.AnimSpaceAccumulatedTransform = Settings.AnimSpaceAccumulatedTransform;
	ConvertOp.InitialAnimRootTransform = Settings.InitialAnimRootTransform;
	ConvertOp.BoneMatchTransform = Settings.BoneMatchTransform;
	ConvertOp.Conversions = Settings.Conversions;
	ConvertOp.CaptureAnimSpaceRoot = Settings.CaptureAnimSpaceRoot;
	ConvertOp.CaptureAnimSpaceAccumulated = Settings.CaptureAnimSpaceAccumulated;
	ConvertOp.CaptureRootMotion = Settings.CaptureRootMotion;
}

TUniquePtr<UE::UAF::FUAFAnimOp> FMovieSceneStoreRootTransformOpDesc::CreateOp() const
{
	return MakeUnique<UE::MovieScene::FMovieSceneStoreRootTransformAnimOp>();
}

void FMovieSceneStoreRootTransformOpDesc::RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const
{
	UE::MovieScene::FMovieSceneStoreRootTransformAnimOp& StoreOp =
		static_cast<UE::MovieScene::FMovieSceneStoreRootTransformAnimOp&>(Op);

	StoreOp.WeakRootMotionData = WeakRootMotionData;
	StoreOp.bComponentHasKeyedTransform = bComponentHasKeyedTransform;
	StoreOp.bRootComponentHasKeyedTransform = bRootComponentHasKeyedTransform;
	StoreOp.bForceRootBoneDestination = bForceRootBoneDestination;
}

TUniquePtr<UE::UAF::FUAFAnimOp> FMovieSceneSetRootTransformAttributeOpDesc::CreateOp() const
{
	return MakeUnique<UE::MovieScene::FMovieSceneSetRootTransformAttributeAnimOp>();
}

void FMovieSceneSetRootTransformAttributeOpDesc::RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const
{
	static_cast<UE::MovieScene::FMovieSceneSetRootTransformAttributeAnimOp&>(Op).Transform = Transform;
}

TUniquePtr<UE::UAF::FUAFAnimOp> FMovieSceneSetRootBoneOpDesc::CreateOp() const
{
	return MakeUnique<UE::MovieScene::FMovieSceneSetRootBoneAnimOp>();
}

void FMovieSceneSetRootBoneOpDesc::RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const
{
	UE::MovieScene::FMovieSceneSetRootBoneAnimOp& Typed =
		static_cast<UE::MovieScene::FMovieSceneSetRootBoneAnimOp&>(Op);
	Typed.RootTransform = RootTransform;
	Typed.bRootMotionIsAuthoritative = bRootMotionIsAuthoritative;
}

TUniquePtr<UE::UAF::FUAFAnimOp> FMovieSceneApplyRootMotionOverrideOpDesc::CreateOp() const
{
	return MakeUnique<UE::MovieScene::FMovieSceneApplyRootMotionOverrideAnimOp>();
}

void FMovieSceneApplyRootMotionOverrideOpDesc::RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const
{
	UE::MovieScene::FMovieSceneApplyRootMotionOverrideAnimOp& Typed =
		static_cast<UE::MovieScene::FMovieSceneApplyRootMotionOverrideAnimOp&>(Op);
	Typed.RootMotion = RootMotion;
	Typed.ChildBoneIndex = ChildBoneIndex;
	Typed.bBlendFirstChildOfRoot = bBlendFirstChildOfRoot;
}

TUniquePtr<UE::UAF::FUAFAnimOp> FMovieSceneBakeRootAttributeToBoneOpDesc::CreateOp() const
{
	return MakeUnique<UE::MovieScene::FMovieSceneBakeRootAttributeToBoneAnimOp>();
}

void FMovieSceneBakeRootAttributeToBoneOpDesc::RefreshOp(UE::UAF::FUAFAnimOp& Op, FUAFAssetInstance* Variables) const
{
	static_cast<UE::MovieScene::FMovieSceneBakeRootAttributeToBoneAnimOp&>(Op).WeakRootMotionData = WeakRootMotionData;
}

UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneExtractRootMotionOpDesc)
UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneConvertRootMotionToWorldSpaceOpDesc)
UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneStoreRootTransformOpDesc)
UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneSetRootTransformAttributeOpDesc)
UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneSetRootBoneOpDesc)
UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneApplyRootMotionOverrideOpDesc)
UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneBakeRootAttributeToBoneOpDesc)
