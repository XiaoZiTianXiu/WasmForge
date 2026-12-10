// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AlphaBlend.h"
#include "BindableValue/UAFBindableTypes.h"
#include "CoreMinimal.h"
#include "Module/UAFMeshTransformComponent.h"
#include "MotionMatchingTraitData.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "PoseSearch/PoseSearchLibrary.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/NonNullPointer.h"
#include "UAF/AnimNodeCore/IUAFNodeComponentCache.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeInterfaceCache.h"
#include "UAF/AnimNodeCore/UAFTransitionDesc.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasAsset.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimNodes/UAFBlendStackNode.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"

#include "MotionMatchingNode.generated.h"

class UBlendSpace;
class UMirrorDataTable;

namespace UE::UAF
{
	struct FMotionMatchingNodeDesc;
	struct IUAFAnimNodeBlendSpacePlayer;

	USTRUCT()
	struct FUAFMotionMatchingWarpAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFMotionMatchingWarpAnimOp)

		FUAFMotionMatchingWarpAnimOp();

		// FUAFAnimOp impl
		virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;
		virtual void NetSerialize(FArchive& Ar) override;

		// Per-frame values resolved by the node's PreUpdate
		bool bEnabled = false;

		UPROPERTY(Transient)
		FPoseSearchBlueprintResult SearchResult;

		FTransform ComponentTransform = FTransform::Identity;

		// The mesh transform with the nearest root offset applied.
		FTransform RootTransform = FTransform::Identity;

		int32 CurrentResultRoleIndex = INDEX_NONE;

		// Authored warp configuration, copied out of the node's desc at construction
		bool bWarpUsingRootBone = true;
		float WarpingRotationRatio = 1.f;
		float WarpingTranslationRatio = 1.f;
		FName WarpingRotationCurveName;
		FName WarpingTranslationCurveName;

#if WITH_EDITORONLY_DATA
		// Debug Object for VisualLogger
		UPROPERTY(Transient)
		TObjectPtr<const UObject> HostObject;
#endif // WITH_EDITORONLY_DATA
	};

	// Performs the motion matching search every update and transitions to the selected animation (the
	// IBlendStack trait dependency becomes the FUAFBlendStackNode base). The pose history comes from the
	// nearest FUAFPoseHistoryNode above this one through IUAFAnimNodePoseHistory (the scoped IPoseHistory
	// trait dependency), or from a named variable when one is set. The interaction warp alignment (the
	// IEvaluate PostEvaluate task) is applied through a PostAnimOp.
	class FMotionMatchingNode : public FUAFBlendStackNode, public IUAFNodeComponentCaches<FUAFMeshTransformComponent>
	{
	public:
		UAF_DECLARE_ANIMNODE(FMotionMatchingNode)

		typedef FMotionMatchingNodeDesc DescType;

		explicit FMotionMatchingNode(EForceInit) : FUAFBlendStackNode(ForceInit) {}
		FMotionMatchingNode(FUAFAnimGraphUpdateContext& Context, const FMotionMatchingNodeDesc& InData);

		// FUAFAnimNode impl
		virtual void NetSerialize(FUAFNetArchive& NetAr) override;
		virtual void NetCollectDescriptors(FUAFNetArchive& NetAr) const override;
		virtual void PostNetSerialize(FUAFAnimGraphUpdateContext& Context) override;
		virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override;
		static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector);

#if UAF_TRACE_ENABLED
		virtual FString GetDebugName() const override;
		virtual UStruct* GetDebugStruct() const override;
#endif

	protected:
		// Required by TUAFAnimNodeDescContainer, which points a clone at the desc copy it read back
		void SetDesc(const FMotionMatchingNodeDesc& InDesc) { Data = &InDesc; }

	private:
		// Resolves the pose history from the binding, or from the nearest Pose History node above.
		// Returns nullptr when neither is available.
		// OutBoundReference keeps a bound history alive, so it must outlive the returned pointer.
		const UE::PoseSearch::IPoseHistory* GetPoseHistory(FUAFAnimGraphUpdateContext& Context, FPoseHistoryReference& OutBoundReference) const;

		// Performs the search, transitions to the selected animation and resolves the warp AnimOp values
		void UpdateSearch(FUAFAnimGraphUpdateContext& Context);

		// Pushes the currently selected animation onto the blend stack (IBlendStack::PushGraph equivalent)
		void JumpToSelectedAnim(FUAFAnimGraphUpdateContext& Context, float DesiredPlayRate);

		// Keeps the playing blend space player when the search re-selects its blend space close to the time it is at,
		// handing it the newly selected blend parameters (FMotionMatchingTrait bTrySkipBlendsForBlendSpaces).
		// Returns false when there is nothing to keep, so the caller blends as usual.
		bool TryKeepPlayingBlendSpace(FUAFAnimGraphUpdateContext& Context, const UBlendSpace* BlendSpace);

		// The table the selected result mirrors with, null when it is not mirrored or its database has none for its role
		UMirrorDataTable* GetSelectedMirrorDataTable() const;

		// The blend space player under us, through the transition and modifiers above it. Null when none is playing.
		IUAFAnimNodeBlendSpacePlayer* FindBlendSpacePlayer() const;

		// Writes the search result to the optional output variable(s) (FMotionMatchingTrait::PublishResults)
		void PublishResults(FUAFAnimGraphUpdateContext& Context) const;

		// A pointer rather than a reference so the EForceInit constructor can leave it uninitialized; a snapshot
		// restores it through the desc table (FUAFNetArchive::SerializeDescriptor)
		TNonNullPtr<const FMotionMatchingNodeDesc> Data { EDefaultConstructNonNullPtr::UnsafeDoNotUse };

		// Persistent motion matching state (FMotionMatchingTrait::FInstanceData::MotionMatchingState)
		FMotionMatchingState MotionMatchingState;

		// The table the mirror node above the current child was made with, null when it has none. A blend space is
		// only kept playing (TryKeepPlayingBlendSpace) for a result that mirrors the same way.
		TObjectPtr<const UMirrorDataTable> ChildMirrorDataTable;

		// Warp alignment AnimOp (FMotionMatchingTrait::PostEvaluate task)
		FUAFMotionMatchingWarpAnimOp WarpAnimOp;

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
		TUAFAnimNodeInterfaceCache<IUAFAnimNodeTimeline> CachedTimelineInterface;
#endif
	};

	// Anim node shared data for motion matching (FMotionMatchingTraitSharedData equivalent).
	// Latent trait properties become directly read UPROPERTYs since the node accesses its desc directly.
	USTRUCT(DisplayName = "Motion Matching")
	struct FMotionMatchingNodeDesc : public FUAFAnimNodeDesc
#if CPP
		, public IUAFAnimNodeDescHasAsset
#endif
	{
		GENERATED_BODY()
		
		// The databases to search, resolved as one unit to support binding.
		UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode))
		FBindableContainer Databases = FBindableContainer::Make<TArray<TObjectPtr<UObject>>>();

		// Binding to read the pose history from, written by a Pose History node.
		// Set it only to reach a collector this node does not sit under.
		// Left unbound, the node uses the nearest Pose History node above it through IUAFAnimNodePoseHistory.
		UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode))
		FBindableStruct PoseHistory = FBindableStruct(FPoseHistoryReference::StaticStruct());

		// @todo: let the node make its own transition node for the blend stack. This needs FUAFBlendStackNode::TransitionTo
		// to accept a FUAFAnimNodePtr as the transition. Until then, the node uses the Transition property below.

		// How to transition between selected animations on the blend stack
		UPROPERTY(EditAnywhere, NoClear, Category = "Default")
		TInstancedStruct<FUAFTransitionDesc> Transition = MakeDefaultTransitionDesc();

		// Don't jump to poses of the same segment that are within the interval this many seconds away from the continuing pose.
		UPROPERTY(EditAnywhere, Category = Settings)
		FFloatInterval PoseJumpThresholdTime = FFloatInterval(0.f, 0.f);

		// Prevent re-selection of poses that have been selected previously within this much time (in seconds) in the past.
		UPROPERTY(EditAnywhere, Category = Settings, meta = (ClampMin = "0"))
		FBindableFloat PoseReselectHistory = 0.3f;

		// Minimum amount of time to wait between searching for a new pose segment.
		UPROPERTY(EditAnywhere, Category = Settings, meta = (ClampMin = "0"))
		FBindableFloat SearchThrottleTime = 0.f;

		// Effective range of play rate that can be applied to the animations (an FFloatInterval).
		UPROPERTY(EditAnywhere, Category = Settings)
		FBindableStruct PlayRate = FBindableStruct(FFloatInterval(1.f, 1.f));

		//UPROPERTY(EditAnywhere, Category = Settings)
		//bool bShouldUseCachedChannelData = false;

		// An FPoseSearchEvent
		UPROPERTY(EditAnywhere, Category = Settings)
		FBindableStruct EventToSearch = FBindableStruct(FPoseSearchEvent());

		// If set to true and the search selects the blend space that is already playing, close to the time it is at,
		// the node keeps playing it at the newly selected blend parameters instead of blending to a new instance of it.
		UPROPERTY(EditAnywhere, Category = "Blend Space")
		FBindableBool bTrySkipBlendsForBlendSpaces = true;

		// How far (in normalized blend space time) the selected time may be from the playing time to skip the blend
		UPROPERTY(EditAnywhere, Category = "Blend Space", meta = (ClampMin = "0"))
		FBindableFloat MaxDeltaAssetTimeToTrySkipBlendsForBlendSpaces = 0.1f;

		// Applied on the next update to control the continuing pose search evaluation.
		UPROPERTY(EditAnywhere, Category = Settings)
		FBindableEnum NextUpdateInterruptMode = FBindableEnum(EPoseSearchInterruptMode::DoNotInterrupt);

		// If set, the motion matching result will be written to this variable
		UPROPERTY(EditAnywhere, Category = Settings)
		FName MotionMatchingResultVariableName = NAME_None;

		UPROPERTY(EditAnywhere, Category = Settings)
		FName AlignmentTransformVariableName;

		// A TArray<FPoseSearchInteractionAvailability>, bound as one unit
		UPROPERTY(EditAnywhere, Category = Interaction)
		FBindableContainer Availabilities = FBindableContainer::Make<TArray<FPoseSearchInteractionAvailability>>();

		UPROPERTY(EditAnywhere, Category = Interaction)
		bool bValidateResultAgainstAvailabilities = true;

		UPROPERTY(EditAnywhere, Category = Interaction)
		FBindableBool bKeepInteractionAlive = false;

		// Experimental, this feature might be removed without warning, not for production use.
		UPROPERTY(EditAnywhere, Category = Interaction)
		FBindableBool bEnableWarp = false;

		UPROPERTY(EditAnywhere, Category = Interaction)
		FBindableBool bWarpUsingRootBone = true;

		UPROPERTY(EditAnywhere, Category = Interaction)
		FBindableFloat WarpingRotationRatio = 1.f;

		UPROPERTY(EditAnywhere, Category = Interaction)
		FBindableFloat WarpingTranslationRatio = 1.f;

		UPROPERTY(EditAnywhere, Category = Interaction)
		FBindableName WarpingRotationCurveName;

		UPROPERTY(EditAnywhere, Category = Interaction)
		FBindableName WarpingTranslationCurveName;

		// FUAFAnimNodeDesc impl
		UAFPOSESEARCH_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
		UAFPOSESEARCH_API virtual void* GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack) override;

		// IUAFAnimNodeDescHasAsset impl
		// The first database stands in for the node's asset, driving the details panel thumbnail
		virtual UObject* GetAsset() const override
		{
			const TArray<TObjectPtr<UObject>>* ConstantDatabases = Databases.GetConstantValuePtr<TArray<TObjectPtr<UObject>>>();
			return ConstantDatabases && !ConstantDatabases->IsEmpty() ? (*ConstantDatabases)[0].Get() : nullptr;
		}

		// NAME_None keeps Databases editable in place: unlike the single-asset player nodes, motion matching
		// searches an array of databases, which the header's single-slot asset selector can't represent.
		virtual FName GetAssetPropertyName() const override { return NAME_None; }

		// A bound Databases input has no constant asset for the selector to show or replace
		virtual bool ShowAssetWidget() const override { return !Databases.HasBinding(); }
	};
}
