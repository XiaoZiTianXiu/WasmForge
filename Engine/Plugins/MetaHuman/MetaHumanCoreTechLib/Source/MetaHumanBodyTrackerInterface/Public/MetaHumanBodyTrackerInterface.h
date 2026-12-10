// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Features/IModularFeature.h"
#include "Pipeline/Pipeline.h"
#include "GameFramework/Actor.h"
#include "FrameRange.h"
#include "Templates/SubclassOf.h"

#if WITH_EDITOR
#include "DetailLayoutBuilder.h"
#endif

#include "MetaHumanBodyTrackerInterface.generated.h"

#define UE_API METAHUMANBODYTRACKERINTERFACE_API



UENUM()
enum class EMetaHumanBodyTrackerMode : uint8
{
	None = 0,
	Realtime,
	Offline
};

UCLASS(MinimalAPI)
class AMetaHumanBodyDriverActorInterface : public AActor
{
	GENERATED_BODY()

public:

	virtual void Initialize() { }

	virtual void Update(const FFrameAnimationData& InAnimationData) { }

	virtual FVector GetDebugRelativeLocation() const { return FVector::ZeroVector; }
	virtual FRotator GetDebugRelativeRotation() const { return FRotator::ZeroRotator; }
	virtual FVector GetCameraRelativeLocation() const { return FVector::ZeroVector; }

	virtual void SetBodyVisualizationParams(bool bInVisible, const FVector& InOffset, const FColor& InColor) { }

	/** The performer's SMPL-FN body, shaped to the solve */
	UPROPERTY()
	TObjectPtr<class USkeletalMesh> SMPLFNSkeletalMesh;
};

class IMetaHumanBodyTrackerInterface : public IModularFeature
{
public:

	virtual ~IMetaHumanBodyTrackerInterface() = default;

	static FName GetModularFeatureName()
	{
		static const FName ModularFeatureName = FName(TEXT("MetaHumanBodyTrackerInterface"));
		return ModularFeatureName;
	}

	class FBodyTrackerDataInterface
	{
	};

	/** Outcome of the pre-process delegate. Anything other than Success aborts pipeline setup. */
	enum class EPreProcessResult : uint8
	{
		Success,
		Failed,
		Cancelled
	};

	/**
	 * Executed by ExtendPipeline on the calling thread (the game thread for MetaHuman Performance) immediately
	 * before offline body tracking processing begins, ie when the first pipeline stage is being built. The
	 * handler may block, eg to fetch resources the tracker needs, as processing starts as soon as ExtendPipeline
	 * returns. If no handler is bound the delegate is skipped and processing continues as normal.
	 */
	DECLARE_DELEGATE_RetVal(EPreProcessResult, FOnPreProcess);

	FOnPreProcess& GetOnPreProcess()
	{
		return OnPreProcess;
	}

	const FOnPreProcess& GetOnPreProcess() const
	{
		return OnPreProcess;
	}

	struct FBodyTrackerInputParams
	{
		EMetaHumanBodyTrackerMode BodyTrackerMode = EMetaHumanBodyTrackerMode::None;

		int32 PipelineStage = -1;
		int32 PipelineFrameRangesIndex = -1;
		TArray<FFrameRange> PipelineFrameRanges;
		TArray<FFrameRange> PipelineExcludedFrames;

		TSharedPtr<UE::MetaHuman::Pipeline::FNode> ImageSrcNode;
		TSharedPtr<UE::MetaHuman::Pipeline::FNode> FaceAnimSrcNode;
		/** Caller-provided DropFrame node in the current pipeline. Optional when no frames are excluded.
		 * Drops excluded frames before the restored image source in stages 1-3 and both animation readers in stage 4.
		 * A caller supplying an image chain must already connect this DropFrame node ahead of that chain.
		 */
		TSharedPtr<UE::MetaHuman::Pipeline::FNode> DropFrameNode;

		TArray64<FFrameAnimationData> AnimationData;

		FFrameRange ImageSequenceRange;

		bool bSkipPreview = false;
		float Fps = 30.0f;
		bool bAutoBodyHeight = true;
		float BodyHeight = 180.0f;
		class UMetaHumanPerformance* Performance = nullptr;
		bool bEnableFootLocking = true;
		bool bEnableTiltCorrection = true;

		TSharedPtr<FBodyTrackerDataInterface> BodyTrackerData;
	};

	struct FBodyTrackerOutputParams
	{
		FString AnimationPinName;
		TSharedPtr<FBodyTrackerDataInterface> BodyTrackerData;
		int32 BodyTrackerFinalPipelineStage = 0;
	};

	virtual bool ExtendPipeline(const FBodyTrackerInputParams& InBodyTrackerInputParams, UE::MetaHuman::Pipeline::FPipeline& InOutPipeline, FBodyTrackerOutputParams& OutBodyTrackerOutputParams) const = 0;

	virtual TSubclassOf<AMetaHumanBodyDriverActorInterface> GetBodyDriverActorClass() const = 0;

	/** The Control Rig to key the body with when the target body mesh has no Default Animating Rig */
	virtual FString GetBodyControlRigAssetPath() const = 0;

	/** The IK retargeter from the SMPL-FN body onto a MetaHuman body */
	virtual FString GetMetaHumanRetargeterAssetPath() const = 0;

	/**
	 * The IK retargeter from the SMPL-FN body onto InTargetMesh, chosen from those the body tracker provides by how
	 * well each one's target IK Rig matches the mesh's skeleton. Loads the candidate retargeters to compare them.
	 * Empty when InTargetMesh is null or none of them can retarget onto it.
	 */
	virtual FString GetRetargeterAssetPath(const USkeletalMesh* InTargetMesh) const = 0;

	/**
	 * Local bone transforms of the SMPL-FN skeleton for each frame's SMPL-FN body, Unreal space, centimetres,
	 * one map per input frame. A frame without body data gets an empty map.
	 */
	virtual void GetSMPLFNBoneTransforms(const TArray64<FFrameAnimationData>& InAnimationData, TArray<TMap<FString, FTransform>>& OutBoneTransforms) const = 0;

	/** The SMPL-FN body as a skinned skeletal mesh on the SMPL-FN skeleton, mesh and reference pose shaped to InShape */
	virtual USkeletalMesh* MakeSMPLFNSkeletalMesh(UObject* InOuter, const TArray<float>& InShape) const = 0;

#if WITH_EDITOR
	virtual void CustomizePerformanceDetails(IDetailLayoutBuilder& InDetailBuilder) const = 0;
#endif

private:

	FOnPreProcess OnPreProcess;
};

#undef UE_API
