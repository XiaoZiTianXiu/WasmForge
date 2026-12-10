// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNode/IUAFAnimNodePoseHistory.h"
#include "BindableValue/UAFBindableOutputTypes.h"
#include "BindableValue/UAFBindableTypes.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "PoseSearch/PoseSearchHistory.h"
#include "Templates/NonNullPointer.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "UAF/AbstractSkeleton/LabelBinding.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"

#include "UAFPoseHistoryNode.generated.h"

class UAbstractSkeletonLabelBinding;
class USkeleton;

namespace UE::UAF
{
	
struct FUAFPoseHistoryNodeDesc;

USTRUCT()
struct FUAFHistoryCollectorPreAnimOp : public FUAFAnimOp
{
	GENERATED_BODY()
	UAF_DECLARE_ANIMOP(FUAFHistoryCollectorPreAnimOp)

	FUAFHistoryCollectorPreAnimOp();

	virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;

	TSharedPtr<UE::PoseSearch::FGenerateTrajectoryPoseHistory> PoseHistory;
};

USTRUCT()
struct FUAFHistoryCollectorPostAnimOp : public FUAFAnimOp
{
	GENERATED_BODY()
	UAF_DECLARE_ANIMOP(FUAFHistoryCollectorPostAnimOp)

	FUAFHistoryCollectorPostAnimOp();

	virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;
	virtual void NetSerialize(FArchive& Ar) override;

	TSharedPtr<UE::PoseSearch::FGenerateTrajectoryPoseHistory> PoseHistory;
	bool bStoreScales = false;
	float DeltaTime = 0.f;

	int32 PoseCount = 0;
	float SamplingInterval = 0.f;
	float RootBoneRecoveryTime = 0.f;
	float RootBoneTranslationRecoveryRatio = 0.f;
	float RootBoneRotationRecoveryRatio = 0.f;

	// @todo: minimize allocations
	TArray<FUAFBoneTransformLabelBinding> CollectedBones;
	TArray<FName> CollectedCurves;

	// Set when CollectedBones or CollectedCurves change between evaluations. The history only rebuilds its bone
	// map and curve list when asked to, so the next evaluation re-resolves the labels and clears this.
	bool bCollectionsChanged = false;

	// What the collected labels were last resolved against. The binding component can swap the label binding
	// while this node lives, and a snapshot restore leaves these unset so the first evaluation re-resolves.
	TWeakObjectPtr<const UAbstractSkeletonLabelBinding> LastLabelBinding;
	TWeakObjectPtr<const USkeleton> LastSkeleton;
};

struct FUAFPoseHistoryNode : public FUAFModifierAnimNode, public IUAFAnimNodePoseHistory
{
	UAF_DECLARE_ANIMNODE(FUAFPoseHistoryNode)

	explicit FUAFPoseHistoryNode(EForceInit) : FUAFModifierAnimNode(ForceInit) {}
	FUAFPoseHistoryNode(FUAFAnimGraphUpdateContext& Context, const FUAFPoseHistoryNodeDesc& InData);

	// FUAFAnimNode impl
	virtual void NetSerialize(FUAFNetArchive& NetAr) override;
	virtual void NetCollectDescriptors(FUAFNetArchive& NetAr) const override;
	virtual void PostNetSerialize(FUAFAnimGraphUpdateContext& Context) override;
	virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
	virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override;

	// IUAFAnimNodePoseHistory impl
	virtual const UE::PoseSearch::IPoseHistory* GetPoseHistory() const override { return PoseHistory.Get(); }

	#if UAF_TRACE_ENABLED
    	virtual FString GetDebugName() const override;
    	virtual UStruct* GetDebugStruct() const override;
    #endif

private:
	// Points both ops at PoseHistory and installs them. A clone builds its own history, so it runs this too.
	void InitializeAnimOps();

	// Resolves the desc settings (bindings included) into the collector op. Runs at construction and every
	// PreUpdate so bound values track their source.
	void UpdateAnimOpSettings(FUAFAssetInstance* Instance);

	// A pointer rather than a reference so the EForceInit constructor can leave it uninitialized; a snapshot
	// restores it through the desc table (FUAFNetArchive::SerializeDescriptor)
	TNonNullPtr<const FUAFPoseHistoryNodeDesc> Data { EDefaultConstructNonNullPtr::UnsafeDoNotUse };

	TSharedPtr<UE::PoseSearch::FGenerateTrajectoryPoseHistory> PoseHistory;

	FUAFHistoryCollectorPreAnimOp PreAnimOp;
	FUAFHistoryCollectorPostAnimOp PostAnimOp;
};


USTRUCT(DisplayName = "Pose History")
struct FUAFPoseHistoryNodeDesc : public FUAFModifierAnimNodeDesc
{
	GENERATED_BODY()

	// This destination can remain Internal; an output binding does not imply Output scope.
	UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode, BindableStructType = "/Script/PoseSearch.PoseHistoryReference"))
	FBindableOutputStruct PoseHistory = FBindableOutputStruct(FPoseHistoryReference::StaticStruct());

	UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode))
	FBindableStruct Trajectory = FBindableStruct(FTransformTrajectory::StaticStruct());

	// The maximum amount of poses that can be stored
	UPROPERTY(EditAnywhere, Category = Settings, meta = (ClampMin = "2"))
	int32 PoseCount = 2;

	// how often in seconds poses are collected (if 0, it will collect every update)
	UPROPERTY(EditAnywhere, Category = Settings, meta = (ClampMin = "0"))
	float SamplingInterval = 0.04f;

	// A TArray<FUAFBoneTransformLabelBinding>, bound as one unit. Each label resolves to a bone through the
	// skeleton's label binding at evaluation time.
	UPROPERTY(EditAnywhere, Category = Settings)
	FBindableContainer CollectedBones = FBindableContainer::Make<TArray<FUAFBoneTransformLabelBinding>>();

	// A TArray<FName>, bound as one unit
	UPROPERTY(EditAnywhere, Category = Settings)
	FBindableContainer CollectedCurves = FBindableContainer::Make<TArray<FName>>();

	// if true pose scales will be cached, otherwise implied to be unitary scales
	UPROPERTY(EditAnywhere, Category = Settings)
	bool bStoreScales = false;

	// time in seconds to recover to the reference skeleton root bone transform by RootBoneTranslationRecoveryRatio and RootBoneRotationRecoveryRatio
	// from any eventual root bone modification. if zero the behaviour will be disabled (Experimental)
	UPROPERTY(EditAnywhere, Category = Experimental, meta = (ClampMin = "0"))
	float RootBoneRecoveryTime = 0.f;

	// ratio to recover to the reference skeleton root bone translation from any eventual root bone modification. zero for no recovery, 1 for full recovery
	UPROPERTY(EditAnywhere, Category = Experimental, meta = (ClampMin = "0", ClampMax = "1", EditCondition = "RootBoneRecoveryTime > 0", EditConditionHides))
	float RootBoneTranslationRecoveryRatio = 1.f;

	// ratio to recover to the reference skeleton root bone rotation from any eventual root bone modification. zero for no recovery, 1 for full recovery
	UPROPERTY(EditAnywhere, Category = Experimental, meta = (ClampMin = "0", ClampMax = "1", EditCondition = "RootBoneRecoveryTime > 0", EditConditionHides))
	float RootBoneRotationRecoveryRatio = 1.f;

	// Name of a variable (of type FPoseHistoryReference or FPoseSearchHistory) to store a reference to the pose history in
	UPROPERTY(EditAnywhere, Category = Experimental)
	FName PoseHistoryReferenceVariable;

	virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
};

}
