// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineRetargetTask.h"
#include "CoreGlobals.h"
#include "Templates/UnrealTemplate.h"
#include "AnimGenOfflineGenerationTiming.h"
#include "AnimGenOfflineRetargeting.h"

#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimSequence.h"
#include "AnimationRuntime.h"
#include "Engine/SkeletalMesh.h"
#include "Retargeter/IKRetargeter.h"
#include "Rig/IKRigDefinition.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineRetargetTask"

namespace UE::AnimGenOffline
{
	EAnimGenOfflineRetargetPreparationResult PrepareRetargetTask(
		FAnimGenOfflineFrameData&& FrameData,
		UIKRetargeter* Retargeter,
		TArray<FName> CaptureBoneNames,
		TArray<int32> CapturedContactPoints,
		TSharedPtr<FAnimGenOfflineRetargetTaskContext, ESPMode::ThreadSafe>& OutContext,
		FText& OutError,
		USkeletalMesh* ActualSourceMesh,
		USkeletalMesh* ActualTargetMesh)
	{
		check(IsInGameThread());
		OutContext.Reset();
		OutError = FText();

		if (Retargeter == nullptr)
		{
			return EAnimGenOfflineRetargetPreparationResult::NotRequired;
		}
		if (!FrameData.IsValid())
		{
			OutError = LOCTEXT("InvalidFrameData", "The generated frame data is invalid.");
			return EAnimGenOfflineRetargetPreparationResult::Failed;
		}

		UIKRetargeter* RetargeterSnapshot = DuplicateObject<UIKRetargeter>(Retargeter, GetTransientPackage());
		if (RetargeterSnapshot == nullptr)
		{
			OutError = LOCTEXT("RetargetSnapshotFailed", "The IK Retargeter could not be copied for background processing.");
			return EAnimGenOfflineRetargetPreparationResult::Failed;
		}
		RetargeterSnapshot->ClearFlags(RF_Public | RF_Standalone | RF_Transactional);
		RetargeterSnapshot->SetFlags(RF_Transient);
		const UIKRigDefinition* SourceIKRig = RetargeterSnapshot->GetIKRig(ERetargetSourceOrTarget::Source);
		const UIKRigDefinition* TargetIKRig = RetargeterSnapshot->GetIKRig(ERetargetSourceOrTarget::Target);
		USkeletalMesh* SourceMesh = ActualSourceMesh ? ActualSourceMesh : (SourceIKRig ? SourceIKRig->GetPreviewMesh() : nullptr);
		USkeletalMesh* TargetMesh = ActualTargetMesh ? ActualTargetMesh : (TargetIKRig ? TargetIKRig->GetPreviewMesh() : nullptr);
		if (SourceMesh == nullptr || TargetMesh == nullptr ||
			SourceMesh->GetSkeleton() == nullptr || TargetMesh->GetSkeleton() == nullptr)
		{
			OutError = LOCTEXT("MissingRetargetMesh", "The IK Retargeter is missing a valid source or target preview mesh.");
			return EAnimGenOfflineRetargetPreparationResult::Failed;
		}

		if (!ValidateRetargetMeshes(*RetargeterSnapshot, *SourceMesh, *TargetMesh, OutError))
		{
			return EAnimGenOfflineRetargetPreparationResult::Failed;
		}

		const TSharedRef<FAnimGenOfflineRetargetTaskContext, ESPMode::ThreadSafe> Context =
			MakeShared<FAnimGenOfflineRetargetTaskContext, ESPMode::ThreadSafe>();
		Context->Retargeter.Reset(Retargeter);
		Context->RetargeterSnapshot.Reset(RetargeterSnapshot);
		Context->RetargeterVersion = Retargeter->GetVersion();
		Context->RetargeterOverrideVersion = Retargeter->GetOverrideVersion();
		Context->SourceMesh.Reset(SourceMesh);
		Context->TargetMesh.Reset(TargetMesh);
		Context->SourceReferenceSkeleton = SourceMesh->GetRefSkeleton();
		Context->NumFrames = FrameData.GetNumFrames() + 1;
		Context->CapturedContactPoints = MoveTemp(CapturedContactPoints);
		Context->BoneCapture.BoneNames = MoveTemp(CaptureBoneNames);

		Context->Processor = MakeUnique<FIKRetargetProcessor>();
		Context->RetargetProfile.FillProfileWithAssetSettings(RetargeterSnapshot);

		FRetargetInitParameters InitParameters;
		InitParameters.SourceSkeletalMesh = SourceMesh;
		InitParameters.TargetSkeletalMesh = TargetMesh;
		InitParameters.RetargeterAsset = RetargeterSnapshot;
		InitParameters.CustomProfile = &Context->RetargetProfile;
		InitParameters.bSuppressWarnings = false;
		Context->Processor->Initialize(InitParameters);
		if (!Context->Processor->IsInitialized())
		{
			OutError = LOCTEXT("RetargetInitializationFailed", "The IK Retargeter could not be initialized.");
			return EAnimGenOfflineRetargetPreparationResult::Failed;
		}

		const FRetargetSkeleton& SourceRetargetSkeleton =
			Context->Processor->GetSkeleton(ERetargetSourceOrTarget::Source);
		const FRetargetSkeleton& TargetRetargetSkeleton =
			Context->Processor->GetSkeleton(ERetargetSourceOrTarget::Target);
		Context->SourceRetargetBoneNames = SourceRetargetSkeleton.BoneNames;
		Context->TargetBoneNames = TargetRetargetSkeleton.BoneNames;

		const int32 NumFrameDataBones = FrameData.GetNumBones();
		Context->FrameDataToSourceReferenceBoneIndices.SetNumUninitialized(NumFrameDataBones);
		for (int32 BoneIndex = 0; BoneIndex < NumFrameDataBones; ++BoneIndex)
		{
			Context->FrameDataToSourceReferenceBoneIndices[BoneIndex] =
				Context->SourceReferenceSkeleton.FindBoneIndex(FrameData.GetBoneName(BoneIndex));
			if (Context->FrameDataToSourceReferenceBoneIndices[BoneIndex] == INDEX_NONE)
			{
				OutError = FText::Format(LOCTEXT("MissingGeneratedBone", "The retarget source mesh is missing generated bone '{0}'."), FText::FromName(FrameData.GetBoneName(BoneIndex)));
				return EAnimGenOfflineRetargetPreparationResult::Failed;
			}
		}

		const int32 NumSourceRetargetBones = Context->SourceRetargetBoneNames.Num();
		Context->SourceRetargetToReferenceBoneIndices.SetNumUninitialized(NumSourceRetargetBones);
		for (int32 BoneIndex = 0; BoneIndex < NumSourceRetargetBones; ++BoneIndex)
		{
			Context->SourceRetargetToReferenceBoneIndices[BoneIndex] =
				Context->SourceReferenceSkeleton.FindBoneIndex(Context->SourceRetargetBoneNames[BoneIndex]);
			if (Context->SourceRetargetToReferenceBoneIndices[BoneIndex] == INDEX_NONE)
			{
				OutError = FText::Format(LOCTEXT("MissingRetargetBone", "The retarget source mesh is missing required bone '{0}'."), FText::FromName(Context->SourceRetargetBoneNames[BoneIndex]));
				return EAnimGenOfflineRetargetPreparationResult::Failed;
			}
		}

		const FReferenceSkeleton& TargetReferenceSkeleton = TargetMesh->GetRefSkeleton();
		const TArray<FTransform>& TargetReferencePose = TargetReferenceSkeleton.GetRefBonePose();
		const int32 NumTargetBones = Context->TargetBoneNames.Num();
		Context->TargetReferenceScaleOffsets.SetNumUninitialized(NumTargetBones);
		Context->TargetBoneTracks.SetNumZeroed(NumTargetBones);
		for (int32 BoneIndex = 0; BoneIndex < NumTargetBones; ++BoneIndex)
		{
			const int32 TargetReferenceBoneIndex =
				TargetReferenceSkeleton.FindBoneIndex(Context->TargetBoneNames[BoneIndex]);
			Context->TargetReferenceScaleOffsets[BoneIndex] = TargetReferenceBoneIndex != INDEX_NONE
				? FVector3f(TargetReferencePose[TargetReferenceBoneIndex].GetScale3D() - FVector::OneVector)
				: FVector3f::ZeroVector;
			Context->TargetBoneTracks[BoneIndex].PosKeys.SetNumUninitialized(Context->NumFrames);
			Context->TargetBoneTracks[BoneIndex].RotKeys.SetNumUninitialized(Context->NumFrames);
			Context->TargetBoneTracks[BoneIndex].ScaleKeys.SetNumUninitialized(Context->NumFrames);
		}

		const int32 NumCaptureBones = Context->BoneCapture.BoneNames.Num();
		Context->CaptureBoneIndices.SetNumUninitialized(NumCaptureBones);
		Context->BoneCapture.ComponentSpacePositions.SetNum(NumCaptureBones);
		for (int32 CaptureIndex = 0; CaptureIndex < NumCaptureBones; ++CaptureIndex)
		{
			Context->CaptureBoneIndices[CaptureIndex] =
				Context->TargetBoneNames.IndexOfByKey(Context->BoneCapture.BoneNames[CaptureIndex]);
			if (Context->CaptureBoneIndices[CaptureIndex] != INDEX_NONE)
			{
				Context->BoneCapture.ComponentSpacePositions[CaptureIndex].SetNumUninitialized(Context->NumFrames);
			}
		}

		Context->SourceFrameData = MoveTemp(FrameData);
		OutContext = Context;
		return EAnimGenOfflineRetargetPreparationResult::Ready;
	}

	void ExecuteRetargetTask(const TSharedRef<FAnimGenOfflineRetargetTaskContext, ESPMode::ThreadSafe>& Context)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_ExecuteRetargetTask);
		FAnimGenOfflineGenerationTiming Timing(TEXT("AnimGenOffline_ExecuteRetargetTask"), Context->NumFrames, Context->TargetBoneNames.Num());

		const int32 NumSourceReferenceBones = Context->SourceReferenceSkeleton.GetNum();
		const int32 NumSourceRetargetBones = Context->SourceRetargetBoneNames.Num();
		const int32 NumTargetBones = Context->TargetBoneNames.Num();
		const TArray<FTransform>& SourceReferencePose = Context->SourceReferenceSkeleton.GetRefBonePose();

		TArray<FTransform> SourceLocalPose;
		TArray<FTransform> SourceReferenceComponentPose;
		TArray<FTransform> SourceRetargetComponentPose;
		TArray<FTransform> TargetLocalPose;
		SourceLocalPose.SetNumUninitialized(NumSourceReferenceBones);
		SourceReferenceComponentPose.SetNumUninitialized(NumSourceReferenceBones);
		SourceRetargetComponentPose.SetNumUninitialized(NumSourceRetargetBones);
		TargetLocalPose.SetNumUninitialized(NumTargetBones);

		Context->Processor->OnPlaybackReset();
		const float DeltaTime = static_cast<float>(Context->SourceFrameData.GetFrameRate().AsInterval());
		const int32 NumFrameDataBones = Context->SourceFrameData.GetNumBones();
		const int32 NumSourceFrames = Context->SourceFrameData.GetNumFrames();
		const FRetargetSkeleton& TargetRetargetSkeleton =
			Context->Processor->GetSkeleton(ERetargetSourceOrTarget::Target);

		for (int32 FrameIndex = 0; FrameIndex < Context->NumFrames; ++FrameIndex)
		{
			if (Context->IsCancellationRequested())
			{
				return;
			}

			const int32 SourceFrameIndex = FMath::Min(FrameIndex, NumSourceFrames - 1);
			SourceLocalPose = SourceReferencePose;
			for (int32 BoneIndex = 0; BoneIndex < NumFrameDataBones; ++BoneIndex)
			{
				const int32 ReferenceBoneIndex = Context->FrameDataToSourceReferenceBoneIndices[BoneIndex];
				if (ReferenceBoneIndex != INDEX_NONE)
				{
					SourceLocalPose[ReferenceBoneIndex] =
						Context->SourceFrameData.GetTransformForBone(SourceFrameIndex, BoneIndex);
				}
			}

			FAnimationRuntime::FillUpComponentSpaceTransforms(
				Context->SourceReferenceSkeleton,
				SourceLocalPose,
				SourceReferenceComponentPose);

			for (int32 BoneIndex = 0; BoneIndex < NumSourceRetargetBones; ++BoneIndex)
			{
				const int32 ReferenceBoneIndex = Context->SourceRetargetToReferenceBoneIndices[BoneIndex];
				SourceRetargetComponentPose[BoneIndex] = ReferenceBoneIndex != INDEX_NONE
					? SourceReferenceComponentPose[ReferenceBoneIndex]
					: FTransform::Identity;
				SourceRetargetComponentPose[BoneIndex].SetScale3D(FVector::OneVector);
			}

			Context->Processor->ApplySourceScaleToPose(SourceRetargetComponentPose);

			FRetargetRunParameters RunParameters;
			RunParameters.SourceGlobalPose = &SourceRetargetComponentPose;
			RunParameters.Profile = &Context->RetargetProfile;
			RunParameters.DeltaTime = DeltaTime;
			const TArray<FTransform>& TargetComponentPose = Context->Processor->RunRetargeter(RunParameters);

			for (int32 CaptureIndex = 0; CaptureIndex < Context->CaptureBoneIndices.Num(); ++CaptureIndex)
			{
				const int32 TargetBoneIndex = Context->CaptureBoneIndices[CaptureIndex];
				if (TargetBoneIndex != INDEX_NONE)
				{
					Context->BoneCapture.ComponentSpacePositions[CaptureIndex][FrameIndex] =
						TargetComponentPose[TargetBoneIndex].GetTranslation();
				}
			}

			TargetRetargetSkeleton.UpdateLocalTransformsBelowBone(-1, TargetLocalPose, TargetComponentPose);

			for (int32 TargetBoneIndex = 0; TargetBoneIndex < NumTargetBones; ++TargetBoneIndex)
			{
				const FTransform& LocalPose = TargetLocalPose[TargetBoneIndex];
				FRawAnimSequenceTrack& BoneTrack = Context->TargetBoneTracks[TargetBoneIndex];
				BoneTrack.PosKeys[FrameIndex] = FVector3f(LocalPose.GetLocation());
				BoneTrack.RotKeys[FrameIndex] = FQuat4f(LocalPose.GetRotation().GetNormalized());

				BoneTrack.ScaleKeys[FrameIndex] =
					FVector3f(LocalPose.GetScale3D()) + Context->TargetReferenceScaleOffsets[TargetBoneIndex];
			}

			Context->NumFramesCompleted.Store(FrameIndex + 1);
		}

		Context->bSucceeded = !Context->IsCancellationRequested();
	}

	bool CommitRetargetTask(UAnimSequence& AnimSequence, const FAnimGenOfflineRetargetTaskContext& Context)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_CommitRetargetTask);
		FAnimGenOfflineGenerationTiming Timing(TEXT("AnimGenOffline_CommitRetargetTask"), Context.NumFrames, Context.TargetBoneNames.Num());

		check(IsInGameThread());
		TGuardValue<ITransaction*> TransactionGuard(GUndo, nullptr);
		const IAnimationDataModel* DataModel = AnimSequence.GetDataModel();
		if (!Context.bSucceeded || !Context.SourceFrameData.IsValid() ||
			Context.TargetMesh.Get() == nullptr || Context.TargetMesh->GetSkeleton() == nullptr ||
			DataModel == nullptr || DataModel->HasBeenPopulated() ||
			Context.NumFrames != Context.SourceFrameData.GetNumFrames() + 1 ||
			Context.TargetBoneNames.IsEmpty() || Context.TargetBoneNames.Num() != Context.TargetBoneTracks.Num())
		{
			return false;
		}
		for (const FRawAnimSequenceTrack& BoneTrack : Context.TargetBoneTracks)
		{
			if (BoneTrack.PosKeys.Num() != Context.NumFrames ||
				BoneTrack.RotKeys.Num() != Context.NumFrames || BoneTrack.ScaleKeys.Num() != Context.NumFrames)
			{
				return false;
			}
		}

		USkeleton* TargetSkeleton = Context.TargetMesh->GetSkeleton();
		AnimSequence.SetSkeleton(TargetSkeleton);
		AnimSequence.SetPreviewMesh(Context.TargetMesh.Get(), false);
		AnimSequence.bEnableRootMotion = true;
		AnimSequence.RetargetSource = NAME_None;
		AnimSequence.SetRetargetSourceAsset(Context.TargetMesh.Get());
		AnimSequence.UpdateRetargetSourceAssetData();
		IAnimationDataController& Controller = AnimSequence.GetController();
		constexpr bool bShouldTransact = false;
		Controller.OpenBracket(LOCTEXT("ApplyRetargetedAnimation", "Applying IK Retargeted Animation"), bShouldTransact);
		Controller.InitializeModel();
		Controller.SetFrameRate(Context.SourceFrameData.GetFrameRate(), bShouldTransact);
		Controller.SetNumberOfFrames(Context.SourceFrameData.GetNumFrames(), bShouldTransact);
		Timing.RecordStage(TEXT("InitializeTargetModel"));

		for (int32 TargetBoneIndex = 0; TargetBoneIndex < Context.TargetBoneNames.Num(); ++TargetBoneIndex)
		{
			const FName TargetBoneName = Context.TargetBoneNames[TargetBoneIndex];
			const FRawAnimSequenceTrack& BoneTrack = Context.TargetBoneTracks[TargetBoneIndex];
			if (!Controller.AddBoneCurve(TargetBoneName, bShouldTransact) ||
				!Controller.SetBoneTrackKeys(TargetBoneName, BoneTrack.PosKeys, BoneTrack.RotKeys, BoneTrack.ScaleKeys, bShouldTransact))
			{
				Controller.CloseBracket(bShouldTransact);
				return false;
			}
		}

		Timing.RecordStage(TEXT("WriteRetargetedBoneTracks"));
		Controller.NotifyPopulated();
		Timing.RecordStage(TEXT("NotifyPopulated"));
		Controller.CloseBracket(bShouldTransact);
		Timing.RecordStage(TEXT("CloseBracket"));
		AnimSequence.RefreshCacheData();
		Timing.RecordStage(TEXT("RefreshCacheData"));
		AnimSequence.CacheDerivedDataForCurrentPlatform();
		Timing.RecordStage(TEXT("CacheDerivedData"));
		return true;
	}
}

#undef LOCTEXT_NAMESPACE
