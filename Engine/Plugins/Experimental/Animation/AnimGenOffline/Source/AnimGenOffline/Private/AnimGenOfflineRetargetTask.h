// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineFrameData.h"
#include "Animation/AnimTypes.h"
#include "ReferenceSkeleton.h"
#include "Retargeter/IKRetargetProcessor.h"
#include "Templates/Atomic.h"
#include "UObject/StrongObjectPtr.h"

class UAnimSequence;
class UIKRetargeter;
class USkeletalMesh;

namespace UE::AnimGenOffline
{
	enum class EAnimGenOfflineRetargetPreparationResult : uint8
	{
		NotRequired,
		Ready,
		Failed,
	};

	struct FAnimGenOfflineRetargetTaskContext
	{
		void RequestCancel()
		{
			bCancellationRequested.Store(true);
		}

		bool IsCancellationRequested() const
		{
			return bCancellationRequested.Load();
		}

		float GetProgress() const
		{
			return NumFrames > 0
				? static_cast<float>(NumFramesCompleted.Load()) / static_cast<float>(NumFrames)
				: 0.0f;
		}

		TStrongObjectPtr<UIKRetargeter> Retargeter;
		TStrongObjectPtr<UIKRetargeter> RetargeterSnapshot;
		TStrongObjectPtr<USkeletalMesh> SourceMesh;
		TStrongObjectPtr<USkeletalMesh> TargetMesh;
		TUniquePtr<FIKRetargetProcessor> Processor;
		FRetargetProfile RetargetProfile;
		FReferenceSkeleton SourceReferenceSkeleton;
		FAnimGenOfflineFrameData SourceFrameData;
		TArray<FName> SourceRetargetBoneNames;
		TArray<FName> TargetBoneNames;
		TArray<int32> FrameDataToSourceReferenceBoneIndices;
		TArray<int32> SourceRetargetToReferenceBoneIndices;
		TArray<FVector3f> TargetReferenceScaleOffsets;
		TArray<int32> CaptureBoneIndices;
		TArray<int32> CapturedContactPoints;
		TArray<FRawAnimSequenceTrack> TargetBoneTracks;
		FAnimGenOfflineRetargetBoneCapture BoneCapture;
		TAtomic<bool> bCancellationRequested = false;
		TAtomic<int32> NumFramesCompleted = 0;
		int32 NumFrames = 0;
		int32 RetargeterVersion = 0;
		int32 RetargeterOverrideVersion = 0;
		bool bSucceeded = false;
	};

	EAnimGenOfflineRetargetPreparationResult PrepareRetargetTask(
		FAnimGenOfflineFrameData&& FrameData,
		UIKRetargeter* Retargeter,
		TArray<FName> CaptureBoneNames,
		TArray<int32> CapturedContactPoints,
		TSharedPtr<FAnimGenOfflineRetargetTaskContext, ESPMode::ThreadSafe>& OutContext,
		FText& OutError,
		USkeletalMesh* ActualSourceMesh = nullptr,
		USkeletalMesh* ActualTargetMesh = nullptr);

	void ExecuteRetargetTask(const TSharedRef<FAnimGenOfflineRetargetTaskContext, ESPMode::ThreadSafe>& Context);

	// Builds a fresh, unpopulated sequence on the target skeleton and returns with compression complete.
	bool CommitRetargetTask(UAnimSequence& AnimSequence, const FAnimGenOfflineRetargetTaskContext& Context);
}
