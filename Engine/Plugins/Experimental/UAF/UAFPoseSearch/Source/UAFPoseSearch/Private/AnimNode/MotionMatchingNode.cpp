// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/MotionMatchingNode.h"

#include "Animation/AnimComposite.h"
#include "Animation/AnimRootMotionProvider.h"
#include "Animation/AnimSequence.h"
#include "Animation/BlendSpace.h"
#include "Animation/MirrorDataTable.h"
#include "AnimNode/IUAFAnimNodePoseHistory.h"
#include "AnimNodes/UAFMirrorNode.h"
#include "IObjectChooser.h"
#include "Module/UAFMeshTransformComponent.h"
#include "PoseSearch/MultiAnimAsset.h"
#include "PoseSearch/PoseSearchContext.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "PoseSearch/PoseSearchDefines.h"
#include "PoseSearch/PoseSearchDerivedData.h"
#include "PoseSearch/PoseSearchHistory.h"
#include "PoseSearch/PoseSearchInteractionLibrary.h"
#include "PoseSearch/PoseSearchInteractionUtils.h"
#include "PoseSearch/PoseSearchResult.h"
#include "PoseSearch/PoseSearchSchema.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescContainer.h"
#include "UAF/AnimNodeCore/UAFAnimNodeFactory.h"
#include "UAF/AnimNodeCore/UAFAnimNodeSerialization.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodes/IUAFAnimNodeBlendSpacePlayer.h"
#include "UAF/AnimNodes/UAFBlendSpaceParameterOverrideNode.h"
#include "UAF/AnimNodes/UAFBlendSpacePlayerNode.h"
#include "UAF/AnimNodes/UAFCompositePlayerNode.h"
#include "UAF/AnimNodes/UAFRootTransform.h"
#include "UAF/AnimNodes/UAFScalePlayRateNode.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/Attributes/AttributeBindingIndex.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAFAssetInstance.h"
#include "Variables/AnimNextVariableReference.h"
#include "VisualLogger/VisualLogger.h"

UAF_IMPLEMENT_ANIMNODE_CLONE(UE::UAF::FMotionMatchingNode);

// Built from code as well as from an asset, and the wrapped form is a node type of its own
UAF_IMPLEMENT_ANIMNODE_CLONE(UE::UAF::TUAFAnimNodeDescContainer<UE::UAF::FMotionMatchingNode>);

#if ENABLE_ANIM_DEBUG
namespace UE::UAF::Private
{
	enum EPlayRateState : int8
	{
		Disabled = 0,
		Enabled = 1,
		PoseSearchOnly = 2
	};
} // namespace UE::UAF::Private

static int32 GVarAnimNodeMotionMatchingPlayRateEnabled = UE::UAF::Private::EPlayRateState::Enabled;
static FAutoConsoleVariableRef CVarAnimNodeMotionMatchingPlayRateEnabled(
	TEXT("a.UAF.MotionMatchingNode.DebugPlayRateEnabled"),
	GVarAnimNodeMotionMatchingPlayRateEnabled,
	TEXT("Toggles if PlayRate is used in motion matching. Same as setting PlayRate to (1,1) when disabled.\n")
	TEXT("0: Completely disable PlayRate usage.\n")
	TEXT("1: Enable all usages of PlayRate.\n")
	TEXT("2: Enable PlayRate in PoseSeach only (Not used in actual playback).\n")
);
#endif // ENABLE_ANIM_DEBUG

namespace UE::UAF
{

namespace Private
{

// TObjectPtr has no archive form for a const element type
template<typename ObjectType>
static void SerializeConstObjectReference(FArchive& Ar, TObjectPtr<const ObjectType>& Object)
{
	UObject* MutableObject = const_cast<UObject*>(static_cast<const UObject*>(Object.Get()));
	Ar << MutableObject;

	if (Ar.IsLoading())
	{
		Object = Cast<ObjectType>(MutableObject);
	}
}

// FPoseSearchBlueprintResult has no archive form of its own, so this has to be kept in step with it
static void SerializeSearchResult(FArchive& Ar, FPoseSearchBlueprintResult& Result)
{
	Ar << Result.SelectedAnim;
	Ar << Result.SelectedTime;
	Ar << Result.bIsContinuingPoseSearch;
	Ar << Result.WantedPlayRate;
	Ar << Result.bLoop;
	Ar << Result.bIsMirrored;
	Ar << Result.BlendParameters;
	SerializeConstObjectReference(Ar, Result.SelectedDatabase);
	Ar << Result.SearchCost;
	Ar << Result.bIsInteraction;
	Ar << Result.Role;
	Ar << Result.RoleIndex;
	Ar << Result.ActorRootTransforms;
	Ar << Result.ActorRootBoneTransforms;

	// Each element is a const TObjectPtr, which TArray's operator<< cannot carry
	int32 NumAnimContexts = Result.AnimContexts.Num();
	Ar << NumAnimContexts;

	if (Ar.IsLoading())
	{
		if (!IsPlausibleSnapshotCount(Ar, NumAnimContexts))
		{
			// The walk checks the error flag after every node and reports which one
			Ar.SetError();
			return;
		}

		Result.AnimContexts.SetNum(NumAnimContexts);
	}

	for (TObjectPtr<const UObject>& AnimContext : Result.AnimContexts)
	{
		SerializeConstObjectReference(Ar, AnimContext);
	}
}

} // namespace Private

//////////////////////////////////////////////////////////////////////////
// FUAFMotionMatchingWarpAnimOp
//
// AnimOp equivalent of FAnimNextMotionMatchingTask::Execute. It consumes one input pose (the
// evaluated selected animation), reads its root motion attribute, and overrides it with the
// interaction warp alignment delta.

FUAFMotionMatchingWarpAnimOp::FUAFMotionMatchingWarpAnimOp()
	: FUAFAnimOp(1, 1)
{
	InitializeAs<FUAFMotionMatchingWarpAnimOp>();
}

void FUAFMotionMatchingWarpAnimOp::NetSerialize(FArchive& Ar)
{
	FUAFAnimOp::NetSerialize(Ar);

	// The per-frame values are resolved every PreUpdate, but a restored tree can be evaluated before it is
	// updated. HostObject stays out: it is an editor-only VisualLogger aid the next PreUpdate reassigns.
	Ar << bEnabled;
	Private::SerializeSearchResult(Ar, SearchResult);
	Ar << ComponentTransform;
	Ar << RootTransform;
	Ar << CurrentResultRoleIndex;
	Ar << bWarpUsingRootBone;
	Ar << WarpingRotationRatio;
	Ar << WarpingTranslationRatio;
	Ar << WarpingRotationCurveName;
	Ar << WarpingTranslationCurveName;
}

void FUAFMotionMatchingWarpAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
{
	using namespace UE::PoseSearch;

	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "Enabled", bEnabled);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "WarpUsingRootBone", bWarpUsingRootBone);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "WarpingRotationRatio", WarpingRotationRatio);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "WarpingTranslationRatio", WarpingTranslationRatio);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "WarpingRotationCurveName", WarpingRotationCurveName);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "WarpingTranslationCurveName", WarpingTranslationCurveName);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "CurrentResultRoleIndex", CurrentResultRoleIndex);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "ComponentTransform", FStructView::Make(ComponentTransform));
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "RootTransform", FStructView::Make(RootTransform));

	if (!bEnabled || CurrentResultRoleIndex == INDEX_NONE)
	{
		return;
	}

	check(SearchResult.bIsInteraction);

	const UMultiAnimAsset* MultiAnimAsset = Cast<UMultiAnimAsset>(SearchResult.SelectedAnim);
	if (!MultiAnimAsset)
	{
		return;
	}

	const int32 NumRoles = MultiAnimAsset->GetNumRoles();
	if (SearchResult.ActorRootTransforms.Num() != NumRoles)
	{
		// warping is supported only for UMultiAnimAsset(s)
		return;
	}

	FPoseValueBundleCoWRef* InputRef = Evaluator.GetEvaluationStack().PeekMutable();
	if (!InputRef)
	{
		return;
	}

	FPoseValueBundle& ValueBundle = InputRef->GetMutable();
	if (ValueBundle.IsEmpty())
	{
		return;
	}

	const FTypedSetSchema* AttributeTypedSet = ValueBundle.GetNamedSet().FindTypedSet<FTransformAnimationAttribute>();
	if (!AttributeTypedSet)
	{
		return;
	}

	const FAttributeSetIndex RootMotionSetIndex = AttributeTypedSet->FindIndex(UE::Anim::IAnimRootMotionProvider::AttributeName);
	if (!RootMotionSetIndex.IsValid())
	{
		return;
	}

	const FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<FTransformAnimationAttribute>();
	TBoundValueMap<FTransformAnimationAttribute>* Map = ValueBundle.GetBoundValueMaps().Find<FTransformAnimationAttribute>(MappingKey);
	if (!Map)
	{
		return;
	}

	FTransform RootMotionDelta = Map->GetValue(RootMotionSetIndex).Value;

	// Read warp ratio curves (FAnimNextMotionMatchingTask::Execute reads them from the keyframe curves)
	float FinalWarpingRotationRatio = WarpingRotationRatio;
	float FinalWarpingTranslationRatio = WarpingTranslationRatio;
	if (const TBoundValueMap<FFloatAnimationAttribute>* Curves = ValueBundle.FindFloatCurves())
	{
		const FTypedSetSchema& CurvesTypedSet = Curves->GetTypedSet();
		if (const FAttributeBindingIndex RotationCurveIndex = CurvesTypedSet.FindBindingIndex(WarpingRotationCurveName))
		{
			if (const FAttributeSetIndex CurveSetIndex = CurvesTypedSet.GetIndex(RotationCurveIndex))
			{
				FinalWarpingRotationRatio = Curves->GetValue(CurveSetIndex).Value;
			}
		}
		if (const FAttributeBindingIndex TranslationCurveIndex = CurvesTypedSet.FindBindingIndex(WarpingTranslationCurveName))
		{
			if (const FAttributeSetIndex CurveSetIndex = CurvesTypedSet.GetIndex(TranslationCurveIndex))
			{
				FinalWarpingTranslationRatio = Curves->GetValue(CurveSetIndex).Value;
			}
		}
	}

	FinalWarpingRotationRatio = FMath::Clamp(FinalWarpingRotationRatio, 0.f, 1.f);
	FinalWarpingTranslationRatio = FMath::Clamp(FinalWarpingTranslationRatio, 0.f, 1.f);

	TArray<FTransform, TInlineAllocator<PreallocatedRolesNum>> FullAlignedTransforms;
	FullAlignedTransforms.SetNum(NumRoles);

	CalculateFullAlignedTransforms(SearchResult, SearchResult.SelectedTime, 0.f, bWarpUsingRootBone, FullAlignedTransforms);

	const FTransform& MeshWithoutOffset = ComponentTransform;
	const FTransform& MeshWithOffset = RootTransform;

	// Note: keep in mind DeltaAlignment is relative to the previous execution frame so we still need to extract and apply the
	// current animation root motion transform to get to the current frame full aligned transform.
	FTransform DeltaAlignment = CalculateDeltaAlignment(MeshWithoutOffset, MeshWithOffset, FullAlignedTransforms[CurrentResultRoleIndex], FinalWarpingRotationRatio, FinalWarpingTranslationRatio);
	// @TODO: This is a HACK. Since our warp is framerate dependent, if our characters are at different heights we may generate excessive z velocity resulting in pops at high frame rates.
	{
		FVector DeltaTranslation = DeltaAlignment.GetTranslation();
		DeltaTranslation.Z = 0.0f;
		DeltaAlignment.SetTranslation(DeltaTranslation);
	}

	RootMotionDelta = DeltaAlignment * RootMotionDelta;
	RootMotionDelta.NormalizeRotation();
	Map->SetValue(RootMotionSetIndex, FTransformAnimationAttribute{ RootMotionDelta });

#if ENABLE_VISUAL_LOG && ENABLE_ANIM_DEBUG && WITH_EDITORONLY_DATA
	if (FVisualLogger::IsRecording())
	{
		static const TCHAR* LogName = TEXT("FUAFMotionMatchingWarpAnimOp");

		for (int32 Index = 0; Index < NumRoles; ++Index)
		{
			const FTransform& ActorRootTransform = SearchResult.ActorRootTransforms[Index];
			const FTransform& FullAlignedTransform = FullAlignedTransforms[Index];

			UE_VLOG_SEGMENT_THICK(HostObject, LogName, Display, FullAlignedTransform.GetLocation(), ActorRootTransform.GetLocation(), FColorList::Orange, 1.f, TEXT(""));
			UE_VLOG_SEGMENT_THICK(HostObject, LogName, Display, ActorRootTransform.GetLocation(), ActorRootTransform.GetLocation() + ActorRootTransform.GetRotation().GetForwardVector() * 35, FColorList::LightGrey, 3.f, TEXT(""));
			UE_VLOG_SEGMENT_THICK(HostObject, LogName, Display, FullAlignedTransform.GetLocation(), FullAlignedTransform.GetLocation() + FullAlignedTransform.GetRotation().GetForwardVector() * 30, FColorList::Orange, 2.f, TEXT(""));
		}

		UE_VLOG_SEGMENT_THICK(HostObject, LogName, Display, MeshWithOffset.GetLocation(), MeshWithOffset.GetLocation() + MeshWithOffset.GetRotation().GetForwardVector() * 35, FColorList::Blue, 3.f, TEXT(""));
		UE_VLOG_SEGMENT_THICK(HostObject, LogName, Display, MeshWithoutOffset.GetLocation(), MeshWithoutOffset.GetLocation() + MeshWithoutOffset.GetRotation().GetForwardVector() * 40, FColorList::Cyan, 4.f, TEXT(""));
	}
#endif // ENABLE_VISUAL_LOG && ENABLE_ANIM_DEBUG
}

//////////////////////////////////////////////////////////////////////////
// FMotionMatchingNode

FMotionMatchingNode::FMotionMatchingNode(FUAFAnimGraphUpdateContext& Context, const FMotionMatchingNodeDesc& InData)
	: FUAFBlendStackNode(Context)
	, Data(&InData)
{
	InitializeAs<FMotionMatchingNode>(Context);

	WarpAnimOp.SetDebugOwner(this);

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
	RegisterInterfaceCache(CachedTimelineInterface);
#endif
}

const UE::PoseSearch::IPoseHistory* FMotionMatchingNode::GetPoseHistory(FUAFAnimGraphUpdateContext& Context, FPoseHistoryReference& OutBoundReference) const
{
	// An explicit binding wins.
	// It is the only way to reach a collector this node does not sit under.
	if (Data->PoseHistory.HasBinding())
	{
		if (Data->PoseHistory.TryGetBoundValue(Context.GetVariablesOwner(), OutBoundReference))
		{
			return OutBoundReference.PoseHistory.Get();
		}

		return nullptr;
	}

	// Raw parents, one node at a time: see IUAFAnimNodePoseHistory for why FindInterface cannot do this
	for (const FUAFAnimNode* Ancestor = GetParent(); Ancestor != nullptr; Ancestor = Ancestor->GetParent())
	{
		if (const IUAFAnimNodePoseHistory* PoseHistoryNode = Cast<IUAFAnimNodePoseHistory>(Ancestor))
		{
			return PoseHistoryNode->GetPoseHistory();
		}
	}

	return nullptr;
}

void FMotionMatchingNode::JumpToSelectedAnim(FUAFAnimGraphUpdateContext& Context, float DesiredPlayRate)
{
	using namespace UE::PoseSearch;

	UAnimationAsset* AnimationAsset = MotionMatchingState.SearchResult.GetAnimationAssetForRole();
	if (!AnimationAsset)
	{
		return;
	}

	const EAnimAssetLoopMode LoopMode = MotionMatchingState.SearchResult.bLoop ? EAnimAssetLoopMode::ForceLoop : EAnimAssetLoopMode::ForceNonLoop;
	const float SelectedTime = MotionMatchingState.SearchResult.SelectedTime;

	// The player and the nodes added over it below are made as one. The scope lets them see each other.
	// This exists so that a dynamically generated notify injection site can come after the nodes that ask for it, such as the mirror.
	FUAFNodeBundleScope NodeBundle;
	TUAFScopedTypeGuard<FUAFNodeBundleScope> NodeBundleGuard(Context, &NodeBundle);

	FUAFAnimNodePtr PlayerNode;
	if (UBlendSpace* BlendSpace = Cast<UBlendSpace>(AnimationAsset))
	{
		if (TryKeepPlayingBlendSpace(Context, BlendSpace))
		{
			return;
		}

		FUAFBlendSpacePlayerNodeDesc BlendSpacePlayerNodeDesc;
		BlendSpacePlayerNodeDesc.BlendSpace = FBindableObject(BlendSpace);
		BlendSpacePlayerNodeDesc.XAxisSamplePoint = MotionMatchingState.SearchResult.BlendParameters.X;
		BlendSpacePlayerNodeDesc.YAxisSamplePoint = MotionMatchingState.SearchResult.BlendParameters.Y;
		BlendSpacePlayerNodeDesc.StartPosition = SelectedTime;
		BlendSpacePlayerNodeDesc.LoopMode = FBindableEnum(LoopMode);
		PlayerNode = MakeAnimNodeWithDesc<FUAFBlendSpacePlayerNode>(Context, BlendSpacePlayerNodeDesc);
	}
	else if (UAnimSequence* Sequence = Cast<UAnimSequence>(AnimationAsset))
	{
		FUAFSequencePlayerNodeDesc SequencePlayerNodeDesc;
		SequencePlayerNodeDesc.Sequence = Sequence;
		SequencePlayerNodeDesc.LoopMode = LoopMode;
		SequencePlayerNodeDesc.StartTime = SelectedTime;
		PlayerNode = MakeAnimNodeWithDesc<FUAFSequencePlayerNode>(Context, SequencePlayerNodeDesc);
	}
	else if (UAnimComposite* Composite = Cast<UAnimComposite>(AnimationAsset))
	{
		FUAFCompositePlayerNodeDesc CompositePlayerNodeDesc;
		CompositePlayerNodeDesc.Composite = Composite;
		CompositePlayerNodeDesc.LoopMode = LoopMode;
		CompositePlayerNodeDesc.StartTime = SelectedTime;
		PlayerNode = MakeAnimNodeWithDesc<FUAFCompositePlayerNode>(Context, CompositePlayerNodeDesc);
	}
	else
	{
		UE_LOGF(LogPoseSearch, Error, "FMotionMatchingNode::JumpToSelectedAnim, unsupported animation asset type");
		return;
	}

	if (!FMath::IsNearlyEqual(DesiredPlayRate, 1.f))
	{
		FUAFScalePlayRateNodeDesc PlayRateDesc;
		PlayRateDesc.PlayRateMultiplier = DesiredPlayRate;
		PlayerNode = MakeAnimNodeWithDesc<FUAFScalePlayRateNode>(Context, PlayRateDesc, PlayerNode);
	}

	UMirrorDataTable* MirrorDataTable = GetSelectedMirrorDataTable();
	if (MirrorDataTable)
	{
		FUAFMirrorNodeDesc MirrorDesc;
		MirrorDesc.bShouldMirror = true;
		MirrorDesc.MirrorDataTable = MirrorDataTable;
		PlayerNode = MakeAnimNodeWithDesc<FUAFMirrorNode>(Context, MirrorDesc, PlayerNode);
	}
	ChildMirrorDataTable = MirrorDataTable;

	TransitionTo(Context, PlayerNode, Data->Transition.GetPtr());
}

bool FMotionMatchingNode::TryKeepPlayingBlendSpace(FUAFAnimGraphUpdateContext& Context, const UBlendSpace* BlendSpace)
{
	FUAFAssetInstance* Instance = Context.GetVariablesOwner();
	if (!Data->bTrySkipBlendsForBlendSpaces.GetValue(Instance))
	{
		return false;
	}

	// The mirror node above the player is made at the jump, with the table of the database the result came from,
	// so a chain that mirrors differently cannot be kept
	if (GetSelectedMirrorDataTable() != ChildMirrorDataTable.Get())
	{
		return false;
	}

	IUAFAnimNodeBlendSpacePlayer* BlendSpacePlayer = FindBlendSpacePlayer();
	if (!BlendSpacePlayer || BlendSpacePlayer->GetBlendSpace() != BlendSpace)
	{
		return false;
	}

	// The search works in normalized blend space time, which is what the continuing pose was synchronized to above.
	// The player's own timeline is the one to compare with: ours is a transition's while one is in progress.
	FUAFAnimNodeTimelineState TimelineState;
	BlendSpacePlayer->GetTimeline().GetTimelineState(TimelineState);
	if (TimelineState.Duration <= 0.0f)
	{
		return false;
	}

	const float PlayingNormalizedTime = TimelineState.CurrentTime / TimelineState.Duration;
	const float MaxDeltaAssetTime = Data->MaxDeltaAssetTimeToTrySkipBlendsForBlendSpaces.GetValue(Instance);
	if (FMath::Abs(PlayingNormalizedTime - MotionMatchingState.SearchResult.SelectedTime) >= MaxDeltaAssetTime)
	{
		return false;
	}

	// The play rate stays as it was when the player was made, like it does for a continuing pose
	BlendSpacePlayer->SetBlendParameters(MotionMatchingState.SearchResult.BlendParameters);
	return true;
}

UMirrorDataTable* FMotionMatchingNode::GetSelectedMirrorDataTable() const
{
	if (!MotionMatchingState.SearchResult.bIsMirrored)
	{
		return nullptr;
	}

	const UPoseSearchDatabase* SelectedDatabase = MotionMatchingState.SearchResult.SelectedDatabase.Get();
	if (!SelectedDatabase || !SelectedDatabase->Schema)
	{
		return nullptr;
	}

	return SelectedDatabase->Schema->GetMirrorDataTable(MotionMatchingState.SearchResult.Role);
}

IUAFAnimNodeBlendSpacePlayer* FMotionMatchingNode::FindBlendSpacePlayer() const
{
	// A transition forwards the query to its target, so this reaches the player most recently jumped to
	const FUAFAnimNodePtr& Child = GetChild();
	return Child ? Child->FindInterface<IUAFAnimNodeBlendSpacePlayer>() : nullptr;
}

void FMotionMatchingNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
{
	SCOPED_NAMED_EVENT(AnimNode_Update_MotionMatching, FColor::Blue);

	PruneTransitions();

	UpdateSearch(Context);

	// The warp modifies the pose of the selected animation. We output the null pose until we have one.
	ValidateSingleChild(WarpAnimOp.bEnabled ? &WarpAnimOp : nullptr);
}

void FMotionMatchingNode::UpdateSearch(FUAFAnimGraphUpdateContext& Context)
{
	using namespace UE::PoseSearch;

	if (!ensure(Data.IsInitialized()))
	{
		return;
	}

	FPoseHistoryReference BoundPoseHistory;
	const UE::PoseSearch::IPoseHistory* PoseHistory = GetPoseHistory(Context, BoundPoseHistory);
	if (!PoseHistory)
	{
		if (const FUAFPropertyBinding* Binding = Data->PoseHistory.GetBinding())
		{
			UE_LOGF(LogPoseSearch, Error, "FMotionMatchingNode::PreUpdate, no pose history from binding '%ls' (the source must be an FPoseHistoryReference written by a Pose History node)", *Binding->SourceVariable.GetName().ToString());
		}
		else
		{
			UE_LOGF(LogPoseSearch, Error, "FMotionMatchingNode::PreUpdate, missing pose history (needs a Pose History node above this one, or a Pose History binding)");
		}
		return;
	}

	const UObject* AnimContext = Context.GetHostObject();
	FUAFAssetInstance* Instance = Context.GetVariablesOwner();

	// synchronizing with the timeline or resetting MotionMatchingState, and conditionally resetting the blend stack
	if (MotionMatchingState.SearchResult.SelectedDatabase == nullptr || MotionMatchingState.SearchResult.SelectedDatabase->Schema == nullptr)
	{
	}
#if WITH_EDITOR
	else if (EAsyncBuildIndexResult::Success != FAsyncPoseSearchDatabasesManagement::RequestAsyncBuildIndex(MotionMatchingState.SearchResult.SelectedDatabase.Get(), ERequestAsyncBuildFlag::ContinueRequest))
	{
		// MotionMatchingState.SearchResult.Database is indexing, and it's not safe to use its previous index properties cached in MotionMatchingState
		MotionMatchingState.Reset();
	}
#endif // WITH_EDITOR

	const float DeltaTime = Context.GetDeltaTime();
	//@todo: figure out the blend time from the Transition
	const float BlendTime = 0.f;

	// A bound Availabilities resolves into a copy; the constant is read in place
	TArray<FPoseSearchInteractionAvailability> BoundAvailabilities;
	TConstArrayView<FPoseSearchInteractionAvailability> Availabilities;
	if (Data->Availabilities.HasBinding())
	{
		BoundAvailabilities = Data->Availabilities.GetValue<TArray<FPoseSearchInteractionAvailability>>(Instance);
		Availabilities = BoundAvailabilities;
	}
	else if (const TArray<FPoseSearchInteractionAvailability>* ConstantAvailabilities = Data->Availabilities.GetConstantValuePtr<TArray<FPoseSearchInteractionAvailability>>())
	{
		Availabilities = *ConstantAvailabilities;
	}

	// MotionMatchInteraction synchronizes and integrates MotionMatchingState.SearchResult internally
	UPoseSearchInteractionLibrary::MotionMatchInteraction(MotionMatchingState.SearchResult, Availabilities, AnimContext, FName(), PoseHistory,
		Data->bValidateResultAgainstAvailabilities, Data->bKeepInteractionAlive.GetValue(Instance), BlendTime, DeltaTime);

	// A Blend Space Parameter Override above us drives the playing blend space, whichever search selected it, so
	// the result describes that position and the continuing pose is evaluated there rather than at the one the
	// search selected (what FAnimNode_MotionMatching does through its BlendParameters pin)
	const bool bIsPlayingBlendSpace = Cast<UBlendSpace>(MotionMatchingState.SearchResult.GetAnimationAssetForRole()) != nullptr;
	if (bIsPlayingBlendSpace)
	{
		if (const FUAFBlendSpaceParametersScope* BlendSpaceParametersScope = Context.FindScoped<FUAFBlendSpaceParametersScope>())
		{
			MotionMatchingState.SearchResult.BlendParameters = BlendSpaceParametersScope->BlendParameters;
		}
	}

	// performing the regular single character motion matching search in case there's no MM interaction
	if (!MotionMatchingState.SearchResult.bIsInteraction)
	{
		// We adjust the motion matching state asset time to the current child node's asset time. This is done
		// because the player node may have ticked more or less time than we expected due to variable dt or the
		// dynamic playback rate adjustment and as such the motion matching state does not update by itself
		float TimelineNormalizedTime = 0.0f;
		// The query starts at us, so the cache targets a node that outlives our children. Each change of our
		// child invalidates it, and our GetInterface forwards the query to that child.
#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
		if (const IUAFAnimNodeTimeline* Timeline = FindInterface<IUAFAnimNodeTimeline>(CachedTimelineInterface))
#else
		if (const IUAFAnimNodeTimeline* Timeline = FindInterface<IUAFAnimNodeTimeline>())
#endif
		{
			FUAFAnimNodeTimelineState TimelineState;
			Timeline->GetTimelineState(TimelineState);
			const float TimelineRealTime = TimelineState.CurrentTime;
			TimelineNormalizedTime = TimelineRealTime;

			// @todo: This is a hack, since we don't have a way to get the normalized timeline of a blendspace yet (pending syncing...?)
			if (bIsPlayingBlendSpace)
			{
				// Convert to normalized time.
				const float TimelineDuration = TimelineState.Duration;
				if (TimelineDuration > 0.0f)
				{
					// NOTE: This doesn't work because AnimNext normalized time does not match database indexing normalized time.
					TimelineNormalizedTime = TimelineRealTime / TimelineDuration;
				}
			}
		}

		MotionMatchingState.SearchResult.SelectedTime = TimelineNormalizedTime;

		TArray<TObjectPtr<const UPoseSearchDatabase>, TInlineAllocator<16, TMemStackAllocator<>>> DatabasesToSearch;
		auto AppendDatabases = [&DatabasesToSearch](const TArray<TObjectPtr<UObject>>& DatabaseObjects)
		{
			for (const TObjectPtr<UObject>& DatabaseObject : DatabaseObjects)
			{
				if (const UPoseSearchDatabase* Database = Cast<UPoseSearchDatabase>(DatabaseObject))
				{
					DatabasesToSearch.AddUnique(Database);
				}
			}
		};

		if (Data->Databases.HasBinding())
		{
			AppendDatabases(Data->Databases.GetValue<TArray<TObjectPtr<UObject>>>(Instance));
		}
		else if (const TArray<TObjectPtr<UObject>>* ConstantDatabases = Data->Databases.GetConstantValuePtr<TArray<TObjectPtr<UObject>>>())
		{
			AppendDatabases(*ConstantDatabases);
		}

		FFloatInterval PoseSearchPlayRate(1.f, 1.f);
		Data->PlayRate.GetValue(Instance, PoseSearchPlayRate);
#if ENABLE_ANIM_DEBUG
		const bool bPoseSearchPlayRateEnabled = GVarAnimNodeMotionMatchingPlayRateEnabled == UE::UAF::Private::EPlayRateState::Enabled || GVarAnimNodeMotionMatchingPlayRateEnabled == UE::UAF::Private::EPlayRateState::PoseSearchOnly;
		PoseSearchPlayRate = bPoseSearchPlayRateEnabled ? PoseSearchPlayRate : FFloatInterval(1.f, 1.f);
#endif // ENABLE_ANIM_DEBUG

		const float SearchThrottleTimeValue = Data->SearchThrottleTime.GetValue(Instance);

		FPoseSearchEvent EventToSearch;
		Data->EventToSearch.GetValue(Instance, EventToSearch);

		FSearchContext SearchContext(0.f, Data->PoseJumpThresholdTime, EventToSearch.GetPlayRateOverriddenEvent(PoseSearchPlayRate));

		FChooserEvaluationContext ChooserEvaluationContext(const_cast<UObject*>(AnimContext));
		if (Instance)
		{
			ChooserEvaluationContext.AddStructViewParam(FStructView::Make(*Instance));
		}
		SearchContext.AddRole(GetCommonDefaultRole(DatabasesToSearch), &ChooserEvaluationContext, PoseHistory);

		// If we can't advance or enough time has elapsed since the last pose jump then search
		bool bSearch = true;
		FSearchResult SearchResult;
		if (MotionMatchingState.ElapsedPoseSearchTime < SearchThrottleTimeValue)
		{
			SearchResult.InitFrom(MotionMatchingState.SearchResult);
			SearchContext.UpdateContinuingPoseSearchResult(SearchResult, SearchResult);
			const bool bCanAdvance = SearchContext.GetContinuingPoseSearchResult().PoseIdx != INDEX_NONE;
			bSearch = !bCanAdvance;
		}

		if (bSearch)
		{
			MotionMatchingState.ElapsedPoseSearchTime = 0.f;

			TArrayView<const UObject*> AssetsToSearch((const UObject**)FMemory_Alloca(DatabasesToSearch.Num() * sizeof(UObject*)), (int32)DatabasesToSearch.Num());
			for (int32 DatabaseToSearchIndex = 0; DatabaseToSearchIndex < DatabasesToSearch.Num(); ++DatabaseToSearchIndex)
			{
				AssetsToSearch[DatabaseToSearchIndex] = DatabasesToSearch[DatabaseToSearchIndex].Get();
			}

			FPoseSearchContinuingProperties ContinuingProperties;
			ContinuingProperties.InitFrom(MotionMatchingState.SearchResult, Data->NextUpdateInterruptMode.GetValue<EPoseSearchInterruptMode>(Instance));
			FSearchResults_Single SearchResults;
			UPoseSearchLibrary::MotionMatch(SearchContext, AssetsToSearch, ContinuingProperties, SearchResults);
			SearchResult = SearchResults.GetBestResult();
		}
		else
		{
			MotionMatchingState.ElapsedPoseSearchTime += DeltaTime;

			// if we didn't perform a search we carry on with the continuing pose search result
			SearchResult = SearchContext.GetContinuingPoseSearchResult();
			SearchResult.bIsContinuingPoseSearch = true;

#if UE_POSE_SEARCH_TRACE_ENABLED
			// in case we skipped the search, we still have to track we would have requested to evaluate DatabasesToSearch and SearchResult.Database
			for (const TObjectPtr<const UPoseSearchDatabase>& DatabaseToSearch : DatabasesToSearch)
			{
				SearchContext.Track(DatabaseToSearch.Get());
			}

			SearchContext.Track(SearchResult.Database.Get());
#endif // UE_POSE_SEARCH_TRACE_ENABLED
		}

		const float WantedPlayRate = CalculateWantedPlayRate(SearchResult, SearchContext, PoseSearchPlayRate, PoseHistory->GetTrajectorySpeedMultiplier(), EventToSearch);
		MotionMatchingState.SearchResult.InitFrom(SearchResult, WantedPlayRate);

		if (const FPoseIndicesHistory* PoseIndicesHistory = PoseHistory->GetPoseIndicesHistory())
		{
			// const casting here is safe since we're in the thread owning the pose history, and it's the correct place to update the previously selected poses
			const_cast<FPoseIndicesHistory*>(PoseIndicesHistory)->Update(SearchResult, DeltaTime, Data->PoseReselectHistory.GetValue(Instance));
		}
	}

	float DesiredPlayRate = MotionMatchingState.SearchResult.WantedPlayRate;
#if ENABLE_ANIM_DEBUG
	DesiredPlayRate = GVarAnimNodeMotionMatchingPlayRateEnabled == UE::UAF::Private::EPlayRateState::Enabled ? DesiredPlayRate : 1.0f;
#endif // ENABLE_ANIM_DEBUG

	const bool bJumpToPose = MotionMatchingState.SearchResult.SelectedAnim && (!MotionMatchingState.SearchResult.bIsContinuingPoseSearch || !HasValidChild());
	if (bJumpToPose)
	{
		JumpToSelectedAnim(Context, DesiredPlayRate);
	}

	PublishResults(Context);

	const bool bEnableWarp = Data->bEnableWarp.GetValue(Instance);
	WarpAnimOp.bWarpUsingRootBone = Data->bWarpUsingRootBone.GetValue(Instance);
	WarpAnimOp.WarpingRotationRatio = Data->WarpingRotationRatio.GetValue(Instance);
	WarpAnimOp.WarpingTranslationRatio = Data->WarpingTranslationRatio.GetValue(Instance);
	WarpAnimOp.WarpingRotationCurveName = Data->WarpingRotationCurveName.GetValue(Instance);
	WarpAnimOp.WarpingTranslationCurveName = Data->WarpingTranslationCurveName.GetValue(Instance);

	// Write the interaction alignment transform variable (FMotionMatchingTrait::PreUpdate)
	if (MotionMatchingState.SearchResult.bIsInteraction && bEnableWarp)
	{
		if (const UMultiAnimAsset* MultiAnimAsset = Cast<UMultiAnimAsset>(MotionMatchingState.SearchResult.SelectedAnim))
		{
			const int32 CurrentResultRoleIndex = GetRoleIndex(MultiAnimAsset, MotionMatchingState.SearchResult.Role);
			if (CurrentResultRoleIndex != INDEX_NONE &&
				MotionMatchingState.SearchResult.ActorRootTransforms.Num() == MotionMatchingState.SearchResult.AnimContexts.Num() &&
				MotionMatchingState.SearchResult.ActorRootBoneTransforms.Num() == MotionMatchingState.SearchResult.AnimContexts.Num())
			{
				const int32 NumRoles = MultiAnimAsset->GetNumRoles();
				TArray<FTransform, TInlineAllocator<PreallocatedRolesNum>> FullAlignedTransforms;
				FullAlignedTransforms.SetNum(NumRoles);

				CalculateFullAlignedTransforms(MotionMatchingState.SearchResult, MultiAnimAsset->GetPlayLength(FVector::ZeroVector), 0.f, WarpAnimOp.bWarpUsingRootBone, FullAlignedTransforms);

				if (Data->AlignmentTransformVariableName != NAME_None && Instance)
				{
					PRAGMA_DISABLE_DEPRECATION_WARNINGS
					Instance->SetVariable(FAnimNextVariableReference(Data->AlignmentTransformVariableName), FullAlignedTransforms[CurrentResultRoleIndex]);
					PRAGMA_ENABLE_DEPRECATION_WARNINGS
				}
			}
		}
	}

	// Resolve the warp AnimOp values for this frame (FMotionMatchingTrait::PostEvaluate)
	WarpAnimOp.bEnabled = false;
	if (bEnableWarp && MotionMatchingState.SearchResult.bIsInteraction)
	{
		if (const UMultiAnimAsset* MultiAnimAsset = Cast<UMultiAnimAsset>(MotionMatchingState.SearchResult.SelectedAnim))
		{
			const int32 CurrentResultRoleIndex = GetRoleIndex(MultiAnimAsset, MotionMatchingState.SearchResult.Role);
			if (CurrentResultRoleIndex != INDEX_NONE)
			{
				// A host that never set a mesh transform would align the warp against the world origin.
				const FUAFMeshTransformComponent* MeshTransform = GetCachedComponent<FUAFMeshTransformComponent>();
				WarpAnimOp.bEnabled = MeshTransform != nullptr && MeshTransform->HasMeshTransform();
				WarpAnimOp.SearchResult = MotionMatchingState.SearchResult;
				WarpAnimOp.ComponentTransform = GetMeshTransformWorld(MeshTransform);
				WarpAnimOp.RootTransform = GetRootTransformWorld(Context, MeshTransform);
				WarpAnimOp.CurrentResultRoleIndex = CurrentResultRoleIndex;
#if ENABLE_ANIM_DEBUG && WITH_EDITORONLY_DATA
				WarpAnimOp.HostObject = AnimContext;
#endif // ENABLE_ANIM_DEBUG && WITH_EDITORONLY_DATA
			}
		}
	}
}

void FMotionMatchingNode::PublishResults(FUAFAnimGraphUpdateContext& Context) const
{
	using namespace UE::PoseSearch;

	const FName ResultOutputVariableName = Data->MotionMatchingResultVariableName;
	if (ResultOutputVariableName == NAME_None)
	{
		return;
	}

	const UPoseSearchDatabase* CurrentResultDatabase = MotionMatchingState.SearchResult.SelectedDatabase.Get();
	if (CurrentResultDatabase == nullptr || CurrentResultDatabase->Schema == nullptr)
	{
		// @todo: should we log a warning?
	}
#if WITH_EDITOR
	else if (EAsyncBuildIndexResult::Success != FAsyncPoseSearchDatabasesManagement::RequestAsyncBuildIndex(CurrentResultDatabase, ERequestAsyncBuildFlag::ContinueRequest))
	{
		UE_LOGF(LogPoseSearch, Warning, "FMotionMatchingNode::PublishResults called while '%ls' is indexing. returning an invalid result..", *CurrentResultDatabase->GetName());
	}
#endif // WITH_EDITOR

	if (FUAFAssetInstance* Instance = Context.GetVariablesOwner())
	{
		FPoseSearchBlueprintResult SearchResultCopy = MotionMatchingState.SearchResult;
		SearchResultCopy.AnimContexts.Reset();
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		Instance->SetVariable(FAnimNextVariableReference(ResultOutputVariableName), SearchResultCopy);
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
	}
}

void* FMotionMatchingNode::GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack)
{
	// Forward timeline queries to our child so upstream nodes can observe what we're playing.
	if (Id == IUAFAnimNodeTimeline::InterfaceId)
	{
		if (const FUAFAnimNodePtr& Child = GetChild())
		{
			if (IUAFAnimNodeTimeline* Timeline = Child->FindInterface<IUAFAnimNodeTimeline>())
			{
				return Timeline;
			}
		}
	}

	return FUAFBlendStackNode::GetInterface(Id, VisitorStack);
}

void FMotionMatchingNode::AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector)
{
	FMotionMatchingNode* That = static_cast<FMotionMatchingNode*>(This);

	FPoseSearchBlueprintResult& SearchResult = That->MotionMatchingState.SearchResult;
	Collector.AddReferencedObject(SearchResult.SelectedAnim);
	Collector.AddReferencedObject(SearchResult.SelectedDatabase);
	Collector.AddReferencedObject(That->ChildMirrorDataTable);

	for (TObjectPtr<const UObject>& AnimContexts : SearchResult.AnimContexts)
	{
		Collector.AddReferencedObject(AnimContexts);
	}

	// WarpAnimOp::SearchResult is a copy of That->MotionMatchingState.SearchResult, so no need to collect from it. 
	// WarpAnimOp::HostObject is Context.GetHostObject() so no need for that as well
}

#if UAF_TRACE_ENABLED
FString FMotionMatchingNode::GetDebugName() const
{
	static FString Name = TEXT("Motion Matching");
	return Name;
}

UStruct* FMotionMatchingNode::GetDebugStruct() const
{
	return FMotionMatchingNodeDesc::StaticStruct();
}
#endif

FUAFAnimNodePtr FMotionMatchingNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
{
	return MakeAnimNode<FMotionMatchingNode>(Context, *this);
}

void* FMotionMatchingNodeDesc::GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack)
{
	if (Id == IUAFAnimNodeDescHasAsset::InterfaceId)
	{
		return static_cast<IUAFAnimNodeDescHasAsset*>(this);
	}

	return nullptr;
}

void FMotionMatchingNode::NetSerialize(FUAFNetArchive& NetAr)
{
	FUAFBlendStackNode::NetSerialize(NetAr);

	NetAr.SerializeDescriptor(Data);

	FUAFMemoryArchive& Ar = NetAr;

	// MotionMatchingState::PoseIndicesHistory is deprecated and unused here: the reselect history lives in
	// the pose history node. The selected animation is child 0, so the tree walk carries it.
	Private::SerializeSearchResult(Ar, MotionMatchingState.SearchResult);
	Ar << MotionMatchingState.ElapsedPoseSearchTime;
	Private::SerializeConstObjectReference(Ar, ChildMirrorDataTable);

	WarpAnimOp.NetSerialize(Ar);

	// Anim contexts are the other interacting characters, spawned at runtime, so a path to one names nothing
	// or a different actor elsewhere. The warp op keeps its own copy of the result after an interaction ends.
	if (!MotionMatchingState.SearchResult.AnimContexts.IsEmpty() || !WarpAnimOp.SearchResult.AnimContexts.IsEmpty())
	{
		UAF_ANIMNODE_STATE_NOT_PORTABLE(FMotionMatchingNode);
	}
}

void FMotionMatchingNode::NetCollectDescriptors(FUAFNetArchive& NetAr) const
{
	FUAFBlendStackNode::NetCollectDescriptors(NetAr);

	if (Data.IsInitialized())
	{
		NetAr.CollectDescriptor(*Data);
	}
}

void FMotionMatchingNode::PostNetSerialize(FUAFAnimGraphUpdateContext& Context)
{
	FUAFBlendStackNode::PostNetSerialize(Context);

	InitializeAs<FMotionMatchingNode>(Context);

	WarpAnimOp.SetDebugOwner(this);
	ValidateSingleChild(WarpAnimOp.bEnabled ? &WarpAnimOp : nullptr);

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
	RegisterInterfaceCache(CachedTimelineInterface);
#endif
}

} // namespace UE::UAF
