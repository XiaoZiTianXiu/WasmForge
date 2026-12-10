// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFPoseHistoryNode.h"

#include "Algo/Compare.h"
#include "Animation/AnimCurveUtils.h"
#include "Animation/BoneReference.h"
#include "Animation/TrajectoryTypes.h"
#include "Containers/ArrayView.h"
#include "PoseHistoryEvaluation.h"
#include "PoseSearch/PoseSearchContext.h"
#include "PoseSearch/PoseSearchDefines.h"
#include "UAFAssetInstance.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/AnimNodeCore/UAFAnimNodeSerialization.h"
#include "Variables/AnimNextVariableReference.h"

UAF_IMPLEMENT_ANIMNODE_CLONE(UE::UAF::FUAFPoseHistoryNode);

namespace UE::UAF
{
const FUAFStackName POSE_HISTORY_STACK_NAME = FName("Pose History Stack");
UE_UAF_REGISTER_STACK_TYPE(UE::PoseSearch::FPoseHistoryEvaluationHelper);

FUAFHistoryCollectorPreAnimOp::FUAFHistoryCollectorPreAnimOp()
	: FUAFAnimOp(0, 0)
{
	InitializeAs<FUAFHistoryCollectorPreAnimOp>();
}

void FUAFHistoryCollectorPreAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
{
	using namespace UE::PoseSearch;

	Evaluator.GetOrCreateStack<FPoseHistoryEvaluationHelper>(POSE_HISTORY_STACK_NAME).Push(FPoseHistoryEvaluationHelper{ PoseHistory });
}

// @todo: revisit this code once a FCSPose<FLODPoseStack> is implemented!
struct FUAFComponentSpacePoseProvider : public UE::PoseSearch::IComponentSpacePoseProvider
{
	FUAFComponentSpacePoseProvider(const FPoseValueBundle& InValueBundle, const USkeleton* InSkeleton)
		: ValueBundle(InValueBundle)
		, Skeleton(InSkeleton)
	{
		DefaultBoneTransforms = ValueBundle.GetNamedSet().GetDefaultAttributeValues().FindBoneTransforms();
		BoneTransforms = ValueBundle.FindBoneTransforms();
		DefaultBoneSet = &DefaultBoneTransforms->GetTypedSet();
		BoneSet = &BoneTransforms->GetTypedSet();

		const int32 NumBones = DefaultBoneTransforms->Num();
		ComponentSpaceFlags.SetNumZeroed(NumBones);
		ComponentSpaceTransforms.SetNum(NumBones);
	}

	virtual FTransform CalculateComponentSpaceTransform(const FSkeletonPoseBoneIndex SkeletonBoneIdx) override
	{
		FTransform& ComponentSpaceTransform = ComponentSpaceTransforms[SkeletonBoneIdx.GetInt()];
		uint8& ComponentSpaceFlag = ComponentSpaceFlags[SkeletonBoneIdx.GetInt()];

		if (ComponentSpaceFlag)
		{
			return ComponentSpaceTransform;
		}

		const FAttributeBindingIndex BoneBindingIndex(SkeletonBoneIdx);

		const FAttributeSetIndex BoneDefaultSetIndex = DefaultBoneSet->GetIndex(BoneBindingIndex);
		const FAttributeSetIndex BoneSetIndex = BoneSet->GetIndex(BoneBindingIndex);

		if (BoneSetIndex.IsValid())
		{
			ComponentSpaceTransform = BoneTransforms->GetValue(BoneSetIndex).Value;
		}
		else
		{
			// @todo: use the skeletal mesh reference pose instead of the skeleton one to account for retargeting
			ComponentSpaceTransform = DefaultBoneTransforms->GetValue(BoneDefaultSetIndex).Value;
		}

		if (!BoneDefaultSetIndex.IsRootBone())
		{
			// If we aren't the root, apply our parent transform
			const FAttributeBindingIndex ParentBindingIndex = DefaultBoneSet->GetBindingIndex(DefaultBoneSet->GetParentIndex(BoneDefaultSetIndex));
			ComponentSpaceTransform *= CalculateComponentSpaceTransform(ParentBindingIndex);
		}

		ComponentSpaceFlag = 1;
		return ComponentSpaceTransform;
	}

	virtual const USkeleton* GetSkeletonAsset() const override
	{
		return Skeleton;
	}

private:
	const FPoseValueBundle& ValueBundle;
	const USkeleton* Skeleton;

	const TBoundValueMap<FBoneTransformAnimationAttribute>* DefaultBoneTransforms;
	const TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms;
	const FTypedSetSchema* DefaultBoneSet = nullptr;
	const FTypedSetSchema* BoneSet = nullptr;

	TArray<uint8, TInlineAllocator<256, TMemStackAllocator<>>> ComponentSpaceFlags;
	TArray<FTransform, TInlineAllocator<256, TMemStackAllocator<>>> ComponentSpaceTransforms;
};

FUAFHistoryCollectorPostAnimOp::FUAFHistoryCollectorPostAnimOp()
	: FUAFAnimOp(1, 1)
{
	InitializeAs<FUAFHistoryCollectorPostAnimOp>();
}

void FUAFHistoryCollectorPostAnimOp::NetSerialize(FArchive& Ar)
{
	FUAFAnimOp::NetSerialize(Ar);

	// Only the label reference of each collected bone travels: the required type is fixed by the binding's
	// constructor and EvaluateValues resolves the bone against the skeleton it is handed
	Ar << DeltaTime;
	Ar << bStoreScales;
	Ar << PoseCount;
	Ar << SamplingInterval;
	Ar << RootBoneRecoveryTime;
	Ar << RootBoneTranslationRecoveryRatio;
	Ar << RootBoneRotationRecoveryRatio;

	int32 NumCollectedBones = CollectedBones.Num();
	Ar << NumCollectedBones;

	if (Ar.IsLoading())
	{
		if (!IsPlausibleSnapshotCount(Ar, NumCollectedBones))
		{
			// The walk checks the error flag after every node and reports which one
			Ar.SetError();
			return;
		}

		CollectedBones.SetNum(NumCollectedBones);
	}

	for (FUAFBoneTransformLabelBinding& CollectedBone : CollectedBones)
	{
		Ar << CollectedBone.LabelReference.LabelCollection;
		Ar << CollectedBone.LabelReference.LabelGuid.Guid;
	}

	Ar << CollectedCurves;
}

void FUAFHistoryCollectorPostAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
{
	using namespace UE::PoseSearch;

	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "StoreScales", bStoreScales);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "DeltaTime", DeltaTime);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "PoseCount", PoseCount);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "SamplingInterval", SamplingInterval);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "RootBoneRecoveryTime", RootBoneRecoveryTime);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "RootBoneTranslationRecoveryRatio", RootBoneTranslationRecoveryRatio);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "RootBoneRotationRecoveryRatio", RootBoneRotationRecoveryRatio);

	const FUAFAnimOpValueEvaluationContext& AnimOpEvaluationContext = Evaluator.GetActiveEvaluationContext();

	const USkeleton* Skeleton = AnimOpEvaluationContext.GetSkeleton();
	FPoseValueBundleCoWRef* InputRef = Evaluator.GetEvaluationStack().PeekMutable();
	FPoseValueBundle& Input = InputRef->GetMutable();

	if (!Input.HasBoneTransforms())
	{
		// Our input pose is empty, fill it with the local space bind pose
		Input.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));
	}

	bool bNeedsReset = false;
	bool bCacheBones = false;

	FMemMark Mark(FMemStack::Get());

	TArray<FBoneIndexType> BoneIndicesWithParents;

	if (PoseCount != PoseHistory->GetMaxNumPoses() || SamplingInterval != PoseHistory->GetSamplingInterval())
	{
		bCacheBones = true;
		PoseHistory->Initialize_AnyThread(PoseCount, SamplingInterval);
	}

	const TNonNullPtr<const UAbstractSkeletonLabelBinding> SkeletonLabelBinding = AnimOpEvaluationContext.GetLabelBinding();
	if (bCollectionsChanged || LastLabelBinding != SkeletonLabelBinding.Get() || LastSkeleton != Skeleton)
	{
		bCacheBones = true;
		bCollectionsChanged = false;
		LastLabelBinding = SkeletonLabelBinding.Get();
		LastSkeleton = Skeleton;
	}

	if (bCacheBones)
	{
		BoneIndicesWithParents.Add(UE::PoseSearch::RootBoneIndexType);

		for (const FUAFBoneTransformLabelBinding& CollectedBone : CollectedBones)
		{
			const TOptional<FAbstractSkeleton_LabelBinding> BindingDesc = SkeletonLabelBinding->FindBinding(CollectedBone.LabelReference);
			if (!BindingDesc.IsSet())
			{
				UE_LOGF(LogPoseSearch, Warning, "FUAFPoseHistoryNode: collected bone label '%ls' (collection '%ls') is not bound in label binding '%ls', skipping it",
					*CollectedBone.LabelReference.FindName().ToString(), *GetNameSafe(CollectedBone.LabelReference.LabelCollection), *SkeletonLabelBinding->GetName());
			}
			else if (CollectedBone.LabelRequiredType != BindingDesc->Label.FindType())
			{
				UE_LOGF(LogPoseSearch, Warning, "FUAFPoseHistoryNode: collected bone label '%ls' is of type '%ls', expected '%ls', skipping it",
					*CollectedBone.LabelReference.FindName().ToString(), *GetNameSafe(BindingDesc->Label.FindType()), *GetNameSafe(CollectedBone.LabelRequiredType));
			}
			else if (BindingDesc->AttributeName == NAME_None)
			{
				UE_LOGF(LogPoseSearch, Warning, "FUAFPoseHistoryNode: collected bone label '%ls' is bound to no bone in label binding '%ls', skipping it",
					*CollectedBone.LabelReference.FindName().ToString(), *SkeletonLabelBinding->GetName());
			}
			else
			{
				FBoneReference TempCollectedBone(BindingDesc->AttributeName);
				TempCollectedBone.Initialize(Skeleton);
				if (TempCollectedBone.HasValidSetup())
				{
					BoneIndicesWithParents.AddUnique(TempCollectedBone.BoneIndex);
				}
			}
		}

		// Build separate index array with parent indices guaranteed to be present. Sort for EnsureParentsPresent.
		BoneIndicesWithParents.Sort();
		FAnimationRuntime::EnsureParentsPresent(BoneIndicesWithParents, Skeleton->GetReferenceSkeleton());
	}

	FBlendedCurve CurveValues;
	if (!CollectedCurves.IsEmpty())
	{
		const TBoundValueMap<FFloatAnimationAttribute>* BoundCurves = Input.FindFloatCurves();
		const TUnboundValueMap<FFloatAnimationAttribute>* UnboundCurves = Input.GetUnboundValueMaps().Find<FFloatAnimationAttribute>();

		const auto GetNameFromIndex = [this](int32 CurveIndex)
			{
				return CollectedCurves[CurveIndex];
			};

		const auto GetValueFromIndex = [this, BoundCurves, UnboundCurves](int32 CurveIndex)
			{
				const FName& CurveName = CollectedCurves[CurveIndex];

				if (BoundCurves != nullptr)
				{
					const FTypedSetSchema& CurvesTypedSet = BoundCurves->GetTypedSet();
					if (const FAttributeBindingIndex CurveBindingIndex = CurvesTypedSet.FindBindingIndex(CurveName))
					{
						// This is a known, bound curve
						if (const FAttributeSetIndex CurveSetIndex = CurvesTypedSet.GetIndex(CurveBindingIndex))
						{
							return BoundCurves->GetValue(CurveSetIndex).Value;
						}
						else
						{
							// This curve is stripped by the named set, use a default value
							return 0.0f;
						}
					}
				}

				// This is an unknown, unbound curve
				const FFloatAnimationAttribute* UnboundCurveValue = UnboundCurves != nullptr ? UnboundCurves->Find(CurveName) : nullptr;
				if (UnboundCurveValue != nullptr)
				{
					return UnboundCurveValue->Value;
				}
				else
				{
					// This curve wasn't found, use a default value
					return 0.0f;
				}
			};

		UE::Anim::FCurveUtils::BuildSorted(CurveValues, CollectedCurves.Num(), GetNameFromIndex, GetValueFromIndex);
	}

	FUAFComponentSpacePoseProvider ComponentSpacePoseProvider(Input, Skeleton);
	PoseHistory->EvaluateComponentSpace_AnyThread(DeltaTime, ComponentSpacePoseProvider, bStoreScales,
		RootBoneRecoveryTime, RootBoneTranslationRecoveryRatio, RootBoneRotationRecoveryRatio,
		bNeedsReset, bCacheBones, BoneIndicesWithParents, CurveValues, CollectedCurves
#if WITH_EDITORONLY_DATA
		, Evaluator.GetHostObject() != nullptr ? UE::PoseSearch::GetContextTransform(Evaluator.GetHostObject(), false) : FTransform::Identity
#endif //WITH_EDITORONLY_DATA
	);

	// Pop and discard
	(void)Evaluator.GetOrCreateStack<FPoseHistoryEvaluationHelper>(POSE_HISTORY_STACK_NAME).Pop();
}

static bool AreLabelBindingsEqual(TConstArrayView<FUAFBoneTransformLabelBinding> Lhs, TConstArrayView<FUAFBoneTransformLabelBinding> Rhs)
{
	if (Lhs.Num() != Rhs.Num())
	{
		return false;
	}

	for (int32 Index = 0; Index < Lhs.Num(); ++Index)
	{
		if (Lhs[Index].LabelReference != Rhs[Index].LabelReference || Lhs[Index].LabelRequiredType != Rhs[Index].LabelRequiredType)
		{
			return false;
		}
	}

	return true;
}

FUAFPoseHistoryNode::FUAFPoseHistoryNode(FUAFAnimGraphUpdateContext& Context, const FUAFPoseHistoryNodeDesc& InData)
	: FUAFModifierAnimNode(Context)
	, Data(&InData)
{
	InitializeAs<FUAFPoseHistoryNode>(Context);
	InitializeModifier(Context, InData);

	PoseHistory = MakeShared<UE::PoseSearch::FGenerateTrajectoryPoseHistory>();

	PreAnimOp.PoseHistory = PoseHistory;
	PreAnimOp.SetDebugOwner(this);

	PostAnimOp.PoseHistory = PoseHistory;
	PostAnimOp.SetDebugOwner(this);

	UpdateAnimOpSettings(Context.GetVariablesOwner());

	InitializeAnimOps();
}

void FUAFPoseHistoryNode::UpdateAnimOpSettings(FUAFAssetInstance* Instance)
{
	PostAnimOp.PoseCount = Data->PoseCount;
	PostAnimOp.SamplingInterval = Data->SamplingInterval;
	PostAnimOp.bStoreScales = Data->bStoreScales;
	PostAnimOp.RootBoneRecoveryTime = Data->RootBoneRecoveryTime;
	PostAnimOp.RootBoneTranslationRecoveryRatio = Data->RootBoneTranslationRecoveryRatio;
	PostAnimOp.RootBoneRotationRecoveryRatio = Data->RootBoneRotationRecoveryRatio;

	if (Data->CollectedBones.HasBinding())
	{
		TArray<FUAFBoneTransformLabelBinding> CollectedBones;
		CollectedBones = Data->CollectedBones.GetValue<TArray<FUAFBoneTransformLabelBinding>>(Instance);
		if (!AreLabelBindingsEqual(CollectedBones, PostAnimOp.CollectedBones))
		{
			PostAnimOp.CollectedBones = MoveTemp(CollectedBones);
			PostAnimOp.bCollectionsChanged = true;
		}
	}
	else if (const TArray<FUAFBoneTransformLabelBinding>* ConstantCollectedBones = Data->CollectedBones.GetConstantValuePtr<TArray<FUAFBoneTransformLabelBinding>>())
	{
		if (!AreLabelBindingsEqual(*ConstantCollectedBones, PostAnimOp.CollectedBones))
		{
			PostAnimOp.CollectedBones = *ConstantCollectedBones;
			PostAnimOp.bCollectionsChanged = true;
		}
	}
	else if (!PostAnimOp.CollectedBones.IsEmpty())
	{
		PostAnimOp.CollectedBones.Reset();
		PostAnimOp.bCollectionsChanged = true;
	}

	// FCurveUtils::BuildSorted expects the names in FNameFastLess order, so the op holds a sorted copy
	if (Data->CollectedCurves.HasBinding())
	{
		TArray<FName> CollectedCurves = Data->CollectedCurves.GetValue<TArray<FName>>(Instance);
		CollectedCurves.Sort(FNameFastLess());
		if (CollectedCurves != PostAnimOp.CollectedCurves)
		{
			PostAnimOp.CollectedCurves = MoveTemp(CollectedCurves);
			PostAnimOp.bCollectionsChanged = true;
		}
	}
	else if (const TArray<FName>* ConstantCollectedCurves = Data->CollectedCurves.GetConstantValuePtr<TArray<FName>>())
	{
		TArray<FName, TInlineAllocator<32>> SortedConstantCurves(*ConstantCollectedCurves);
		SortedConstantCurves.Sort(FNameFastLess());
		if (!Algo::Compare(SortedConstantCurves, PostAnimOp.CollectedCurves))
		{
			PostAnimOp.CollectedCurves = SortedConstantCurves;
			PostAnimOp.bCollectionsChanged = true;
		}
	}
	else if (!PostAnimOp.CollectedCurves.IsEmpty())
	{
		PostAnimOp.CollectedCurves.Reset();
		PostAnimOp.bCollectionsChanged = true;
	}
}

void FUAFPoseHistoryNode::InitializeAnimOps()
{
	check(PoseHistory.IsValid());

	PreAnimOp.PoseHistory = PoseHistory;
	PreAnimOp.SetDebugOwner(this);

	PostAnimOp.PoseHistory = PoseHistory;
	PostAnimOp.SetDebugOwner(this);

	SetPreAnimOp(&PreAnimOp);
	SetPostAnimOp(&PostAnimOp);
}

void FUAFPoseHistoryNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
{
	SCOPED_NAMED_EVENT(AnimNode_Update_PoseHistory, FColor::Blue);

	if (ensure(Data.IsInitialized()))
	{
		FUAFAssetInstance* Instance = Context.GetVariablesOwner();

		if (Data->Trajectory.HasBinding())
		{
			FTransformTrajectory TransformTrajectory;
			// probably need a way to get a pointer to trajectory to avoid array copies
			if (Data->Trajectory.TryGetBoundValue(Instance, TransformTrajectory))
			{
				PoseHistory->SetTrajectory(TransformTrajectory);
			}
			else
			{
				UE_LOGF(LogPoseSearch, Error, "FUAFPoseHistoryNode::PreUpdate, failed to read the trajectory from binding '%ls' (the source must be an FTransformTrajectory)", *Data->Trajectory.GetBinding()->SourceVariable.GetName().ToString());
			}
		}

		if (Data->PoseHistory.HasBinding())
		{
			FPoseHistoryReference Reference;
			Reference.PoseHistory = PoseHistory;
			Data->PoseHistory.SetValue(Instance, Reference);
		}

		if (Data->PoseHistoryReferenceVariable != NAME_None && Instance != nullptr)
		{
			FPoseHistoryReference Reference;
			Reference.PoseHistory = PoseHistory;
			PRAGMA_DISABLE_DEPRECATION_WARNINGS
			const FAnimNextVariableReference Variable(Data->PoseHistoryReferenceVariable);
			PRAGMA_ENABLE_DEPRECATION_WARNINGS
			if (Instance->SetVariable(Variable, Reference) != EPropertyBagResult::Success
				&& Instance->SetVariable(Variable, PoseHistory->GetPoseSearchHistory()) != EPropertyBagResult::Success)
			{
				UE_LOGF(LogPoseSearch, Error, "FUAFPoseHistoryNode::PreUpdate, failed to set pose history to variable '%ls' (variable must be of type FPoseHistoryReference or FPoseSearchHistory)", *Data->PoseHistoryReferenceVariable.ToString());
			}
		}

		UpdateAnimOpSettings(Instance);
	}

	PostAnimOp.DeltaTime = Context.GetDeltaTime();
}

void* FUAFPoseHistoryNode::GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack)
{
	if (Id == IUAFAnimNodePoseHistory::InterfaceId)
	{
		return static_cast<IUAFAnimNodePoseHistory*>(this);
	}

	return FUAFModifierAnimNode::GetInterface(Id, VisitorStack);
}

FUAFAnimNodePtr FUAFPoseHistoryNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
{
	return MakeAnimNode<FUAFPoseHistoryNode>(Context, *this);
}

#if UAF_TRACE_ENABLED
	FString FUAFPoseHistoryNode::GetDebugName() const
	{
		static FString Name("Pose History");
		return Name;
	}

	UStruct* FUAFPoseHistoryNode::GetDebugStruct() const
	{
		return FUAFPoseHistoryNodeDesc::StaticStruct();
	}
#endif	
	void FUAFPoseHistoryNode::NetSerialize(FUAFNetArchive& NetAr)
	{
		FUAFModifierAnimNode::NetSerialize(NetAr);

		NetAr.SerializeDescriptor(Data);

		FUAFMemoryArchive& Ar = NetAr;

		bool bHasPoseHistory = PoseHistory.IsValid();
		Ar << bHasPoseHistory;

		if (Ar.IsLoading())
		{
			if (bHasPoseHistory && !PoseHistory.IsValid())
			{
				// A clone gets its own history holding a copy of the collected poses, not a second reference to
				// the captured node's. PostNetSerialize points the ops at it.
				PoseHistory = MakeShared<UE::PoseSearch::FGenerateTrajectoryPoseHistory>();
			}
			else if (!bHasPoseHistory && PoseHistory.IsValid())
			{
				// A live collector always has a history, and its ops dereference it, so a record without one
				// does not describe this node. Refused rather than leaving the ops dangling.
				Ar.SetError();
				return;
			}

			// Otherwise a restore onto a live tree reads into the history the node already has. Nothing runs
			// PostNetSerialize on that path, so replacing it would leave both ops and every reader holding the
			// old one while the restored poses sat in an object nothing collects into.
		}

		if (bHasPoseHistory)
		{
			// FGenerateTrajectoryPoseHistory's own members only matter once bGenerateTrajectory is set, and
			// this node never sets it: it feeds the trajectory in from a variable every PreUpdate instead
			Ar << PoseHistory->EditPoseSearchHistory();
		}

		PostAnimOp.NetSerialize(Ar);

		// The reselect record a motion matching node keeps in the history is keyed by FObjectKey, which only
		// names an object in this process. It is empty unless something searches against this collector.
		const UE::PoseSearch::FPoseIndicesHistory* PoseIndicesHistory = PoseHistory.IsValid() ? PoseHistory->GetPoseIndicesHistory() : nullptr;
		if (PoseIndicesHistory != nullptr && !PoseIndicesHistory->IndexToTime.IsEmpty())
		{
			UAF_ANIMNODE_STATE_NOT_PORTABLE(FUAFPoseHistoryNode);
		}
	}

	void FUAFPoseHistoryNode::NetCollectDescriptors(FUAFNetArchive& NetAr) const
	{
		FUAFModifierAnimNode::NetCollectDescriptors(NetAr);

		if (Data.IsInitialized())
		{
			NetAr.CollectDescriptor(*Data);
		}
	}

	void FUAFPoseHistoryNode::PostNetSerialize(FUAFAnimGraphUpdateContext& Context)
	{
		FUAFModifierAnimNode::PostNetSerialize(Context);

		InitializeAs<FUAFPoseHistoryNode>(Context);

		if (PoseHistory.IsValid())
		{
			InitializeAnimOps();
		}
	}

}
