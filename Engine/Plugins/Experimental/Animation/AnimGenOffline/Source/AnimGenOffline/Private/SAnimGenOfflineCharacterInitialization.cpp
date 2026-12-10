// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SAnimGenOfflineAddCharacterDialog.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/MiscTrace.h"
#include "AnimGenOfflineCharacterFavoriteAsset.h"
#include "AnimGenOfflineCharacterFavoriteStore.h"
#include "AnimGenOfflineCharacterRigSelection.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "ISequencer.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineRetargeting.h"
#include "Animation/Skeleton.h"
#include "Async/Async.h"
#include "AnimGenOfflineValidationTask.h"
#include "ReferenceSkeleton.h"
#include "Retargeter/IKRetargeter.h"
#include "Rig/IKRigDefinition.h"
#include "Logging/LogMacros.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/AssetData.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StreamableManager.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformTime.h"
#include "Modules/ModuleManager.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/UObjectGlobals.h"

DEFINE_LOG_CATEGORY_STATIC(LogAnimGenOfflineCharacterInitialization, Log, All);

#define LOCTEXT_NAMESPACE "AnimGenOfflineCharacterInitialization"

namespace UE::AnimGenOffline
{
	struct SAnimGenOfflineAddCharacterDialog::FRetargeterValidationTask
	{
		struct FMeshSnapshot
		{
			FReferenceSkeleton MeshBones;
			FReferenceSkeleton SkeletonBones;
			FSoftObjectPath SkeletonPath;
			TArray<FSoftObjectPath> CompatibleSkeletons;
			FName MeshName;

			static FMeshSnapshot Capture(const USkeletalMesh& Mesh)
			{
				FMeshSnapshot Snapshot;
				Snapshot.MeshName = Mesh.GetFName();
				Snapshot.MeshBones = Mesh.GetRefSkeleton();
				const USkeleton* Skeleton = Mesh.GetSkeleton();
				if (Skeleton)
				{
					Snapshot.SkeletonPath = FSoftObjectPath(Skeleton);
					Snapshot.SkeletonBones = Skeleton->GetReferenceSkeleton();
					Snapshot.CompatibleSkeletons.Reserve(Skeleton->GetCompatibleSkeletons().Num());
					for (const TSoftObjectPtr<USkeleton>& Compatible : Skeleton->GetCompatibleSkeletons())
					{
						Snapshot.CompatibleSkeletons.Add(Compatible.ToSoftObjectPath());
					}
				}
				return Snapshot;
			}
		};

		struct FChainSnapshot
		{
			FName Name;
			FName StartBone;
			FName EndBone;
		};

		struct FSideSnapshot
		{
			FMeshSnapshot PreviewMesh;
			TArray<FChainSnapshot> Chains;
			FName Pelvis;
			bool bAvailable = false;
		};

		struct FOverrideSnapshot
		{
			FName AssetName;
			FSideSnapshot Sides[2];
			bool bReverse = false;

			static FOverrideSnapshot Capture(const UIKRetargeter& Retargeter, bool bIsReverse)
			{
				FOverrideSnapshot Snapshot;
				Snapshot.AssetName = Retargeter.GetFName();
				Snapshot.bReverse = bIsReverse;
				for (int32 SideIndex = 0; SideIndex < UE_ARRAY_COUNT(Snapshot.Sides); ++SideIndex)
				{
					const UIKRigDefinition* Rig = Retargeter.GetIKRig(SideIndex == 0 ? ERetargetSourceOrTarget::Source : ERetargetSourceOrTarget::Target);
					const USkeletalMesh* PreviewMesh = Rig ? Rig->PreviewSkeletalMesh.Get() : nullptr;
					if (!Rig || !PreviewMesh || PreviewMesh->IsCompiling())
					{
						continue;
					}
					FSideSnapshot& Side = Snapshot.Sides[SideIndex];
					Side.bAvailable = true;
					Side.PreviewMesh = FMeshSnapshot::Capture(*PreviewMesh);
					Side.Pelvis = Rig->GetPelvis();
					Side.Chains.Reserve(Rig->GetRetargetChains().Num());
					for (const FBoneChain& Chain : Rig->GetRetargetChains())
					{
						Side.Chains.Add({Chain.ChainName, Chain.StartBone.BoneName, Chain.EndBone.BoneName});
					}
				}
				return Snapshot;
			}
		};

		struct FSnapshot
		{
			FMeshSnapshot GenerationMesh;
			FMeshSnapshot CharacterMesh;
			TArray<FOverrideSnapshot> Overrides;
		};

		enum class EFailure : uint8
		{
			None,
			Skeleton,
			Pelvis,
			Chain
		};

		struct FResult
		{
			EFailure Failure = EFailure::None;
			FName AssetName;
			FName MeshName;
			FName ChainName;
			bool bSource = true;
			bool bSameSkeletons = false;
		};

		static bool AreSkeletonsCompatible(const FMeshSnapshot& Character, const FMeshSnapshot& Generation, const std::atomic<bool>& bCanceled)
		{
			if (Character.SkeletonPath.IsNull() || Generation.SkeletonPath.IsNull())
			{
				return false;
			}
			if (Character.SkeletonPath == Generation.SkeletonPath || Character.CompatibleSkeletons.Contains(Generation.SkeletonPath) ||
				Generation.CompatibleSkeletons.Contains(Character.SkeletonPath))
			{
				return true;
			}
			const FReferenceSkeleton& CharacterBones = Character.SkeletonBones;
			const FReferenceSkeleton& GenerationBones = Generation.SkeletonBones;
			if (GenerationBones.GetRawBoneNum() == 0 || GenerationBones.GetRawBoneNum() > CharacterBones.GetRawBoneNum())
			{
				return false;
			}
			for (int32 BoneIndex = 0; BoneIndex < GenerationBones.GetRawBoneNum(); ++BoneIndex)
			{
				if (bCanceled.load(std::memory_order_relaxed))
				{
					return false;
				}
				const int32 CharacterIndex = CharacterBones.FindRawBoneIndex(GenerationBones.GetRawRefBoneInfo()[BoneIndex].Name);
				if (CharacterIndex == INDEX_NONE)
				{
					return false;
				}
				const int32 CharacterParent = CharacterBones.GetRawRefBoneInfo()[CharacterIndex].ParentIndex;
				const int32 GenerationParent = GenerationBones.GetRawRefBoneInfo()[BoneIndex].ParentIndex;
				const FName CharacterParentName = CharacterParent == INDEX_NONE ? NAME_None : CharacterBones.GetRawRefBoneInfo()[CharacterParent].Name;
				const FName GenerationParentName = GenerationParent == INDEX_NONE ? NAME_None : GenerationBones.GetRawRefBoneInfo()[GenerationParent].Name;
				if (CharacterParentName != GenerationParentName || !CharacterBones.GetRawRefBonePose()[CharacterIndex].Equals(GenerationBones.GetRawRefBonePose()[BoneIndex]))
				{
					return false;
				}
			}
			return true;
		}

		static FResult Compare(const FSnapshot& Snapshot, const std::atomic<bool>& bCanceled)
		{
			FResult Result;
			Result.bSameSkeletons = AreSkeletonsCompatible(Snapshot.CharacterMesh, Snapshot.GenerationMesh, bCanceled) &&
				CanUseReferencePoseDirectly(Snapshot.GenerationMesh.MeshBones, Snapshot.CharacterMesh.MeshBones);
			for (const FOverrideSnapshot& Override : Snapshot.Overrides)
			{
				Result.AssetName = Override.AssetName;
				for (int32 SideIndex = 0; SideIndex < UE_ARRAY_COUNT(Override.Sides); ++SideIndex)
				{
					const FSideSnapshot& Side = Override.Sides[SideIndex];
					const FMeshSnapshot& Mesh = (SideIndex == 0) != Override.bReverse ? Snapshot.GenerationMesh : Snapshot.CharacterMesh;
					Result.MeshName = Mesh.MeshName;
					Result.bSource = SideIndex == 0;
					if (!Side.bAvailable || !AreSkeletonsCompatible(Mesh, Side.PreviewMesh, bCanceled))
					{
						Result.Failure = EFailure::Skeleton;
						return Result;
					}
					const FReferenceSkeleton& Bones = Mesh.MeshBones;
					if (Bones.GetNum() == 0 || (!Side.Pelvis.IsNone() && Bones.FindBoneIndex(Side.Pelvis) == INDEX_NONE))
					{
						Result.Failure = EFailure::Pelvis;
						return Result;
					}
					for (const FChainSnapshot& Chain : Side.Chains)
					{
						if (bCanceled.load(std::memory_order_relaxed))
						{
							return {};
						}
						const int32 StartIndex = Bones.FindBoneIndex(Chain.StartBone);
						int32 CurrentIndex = Bones.FindBoneIndex(Chain.EndBone);
						while (CurrentIndex != INDEX_NONE && CurrentIndex != StartIndex)
						{
							if (bCanceled.load(std::memory_order_relaxed))
							{
								return {};
							}
							CurrentIndex = Bones.GetParentIndex(CurrentIndex);
						}
						if (StartIndex == INDEX_NONE || CurrentIndex == INDEX_NONE)
						{
							Result.Failure = EFailure::Chain;
							Result.ChainName = Chain.Name;
							return Result;
						}
					}
				}
			}
			return Result;
		}

		TAnimGenOfflineValidationTask<FResult> Task;
		FResult Result;
		uint64 Revision = 0;
		int32 OverrideDirectionIndex = 0;
		int32 AutomaticDirectionIndex = 0;
		bool bAutomaticComparisonStarted = false;
		bool bCompared = false;
	};

	SAnimGenOfflineAddCharacterDialog::SAnimGenOfflineAddCharacterDialog() = default;

	SAnimGenOfflineAddCharacterDialog::~SAnimGenOfflineAddCharacterDialog()
	{
		StopCharacterValidation();
		CancelInitialization();
	}

	void SAnimGenOfflineAddCharacterDialog::StartInitialization()
	{
		check(IsInGameThread());
		if (!bInitializing || bClosing || InitializationTimer.IsValid())
		{
			return;
		}
		InitializationStartTime = FPlatformTime::Seconds();
		bInitializationCancelRequested = false;
		const TWeakPtr<SAnimGenOfflineAddCharacterDialog> WeakDialog = SharedThis(this);
		InitializationTimer = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakDialog](float DeltaTime)
		{
			const TSharedPtr<SAnimGenOfflineAddCharacterDialog> Dialog = WeakDialog.Pin();
			return Dialog && Dialog->TickInitialization(DeltaTime);
		}));
	}

	void SAnimGenOfflineAddCharacterDialog::QueueCharacterInitialization(EInitializationStage Stage)
	{
		check(IsInGameThread());
		if (bClosing || bApplyingCharacterSettings)
		{
			return;
		}
		const bool bSourceReplacement = Stage == EInitializationStage::LoadCharacter;
		if (!bSourceReplacement && bInitializing && InitializationStage <= EInitializationStage::ApplyCharacter)
		{
			Stage = EInitializationStage::LoadCharacter;
		}
		else if (!bSourceReplacement && bInitializing && InitializationStage <= EInitializationStage::RecommendMainMesh)
		{
			Stage = EInitializationStage::LoadMeshRecommendation;
		}
		++InitializationRevision;
		InitializationLoadStartTime = 0.0;
		NumInitializationLoadingAssets = 0;
		bUserRequestedInitialization = true;
		if (!bInitializationRestartQueued || Stage < QueuedInitializationStage)
		{
			QueuedInitializationStage = Stage;
		}
		if (bSourceReplacement)
		{
			RememberedFavoriteId = Options.CharacterFavoriteId;
			CharacterMeshChoices.Reset();
		}
		bInitializationRestartQueued = true;
		RememberedCharacterSettings = CaptureCharacterSettings();
		RememberedCharacterSourceMode = CharacterSourceMode;
		PendingInitialFavoriteId = Options.CharacterFavoriteId;
		RetargeterValidationError = FText::GetEmpty();
		CharacterRigStatus = FText::GetEmpty();
		ResolvedControlRigAssetPath.Reset();
		CompatibleControlRigAssets.Reset();
		bCharacterRigResolved = false;
		bRetargetersValidated = false;
		bInitializing = true;
		InitializationStartTime = FPlatformTime::Seconds();
		StartInitialization();
	}

	void SAnimGenOfflineAddCharacterDialog::RestartCharacterInitialization(const FAnimGenOfflineCharacterSettings& Settings, FName FavoriteId)
	{
		check(IsInGameThread());
		if (bClosing)
		{
			return;
		}
		Options.CharacterFavoriteId = FavoriteId;
		ApplyCharacterSettings(Settings);
		QueueCharacterInitialization(EInitializationStage::LoadCharacter);
	}

	void SAnimGenOfflineAddCharacterDialog::ApplyQueuedInitialization()
	{
		if (!bInitializationRestartQueued || InitializationStage <= EInitializationStage::BuildFavorites)
		{
			return;
		}
		TGuardValue<bool> AdvanceGuard(bAdvancingInitialization, true);
		const uint64 RequestRevision = InitializationRevision;
		const EInitializationStage RequestedStage = QueuedInitializationStage;
		bInitializationRestartQueued = false;
		TArray<TSharedPtr<FStreamableHandle>> PreviousHandles = MoveTemp(InitializationLoadHandles);
		if (RetargeterLoadHandle)
		{
			PreviousHandles.Add(MoveTemp(RetargeterLoadHandle));
		}
		PreviousHandles.Append(MoveTemp(RetargeterAuxiliaryLoadHandles));
		RetargeterValidationTask.Reset();
		RetargeterRequiredPaths.Reset();
		bRetargeterLoadRequested = false;
		bRetargeterPreviewsRequested = false;
		TSharedPtr<FAnimGenOfflineCharacterRigResolver> PreviousResolver = MoveTemp(InitializationRigResolver);
		TSharedPtr<FAnimGenOfflinePreparedCharacter> PreviousCharacter;
		PendingInitializationPaths.Reset();
		RequiredInitializationPaths.Reset();
		RigPreparedCharacter.Reset();
		if (RequestedStage == EInitializationStage::LoadCharacter)
		{
			PreviousCharacter = MoveTemp(Options.PreparedCharacter);
			CharacterMeshChoices.Reset();
			if (CharacterPreparationTimer)
			{
				UnRegisterActiveTimer(CharacterPreparationTimer.ToSharedRef());
				CharacterPreparationTimer.Reset();
			}
		}
		for (const TSharedPtr<FStreamableHandle>& Handle : PreviousHandles)
		{
			if (Handle)
			{
				Handle->CancelHandle();
			}
		}
		if (PreviousResolver)
		{
			PreviousResolver->Cancel();
		}
		PreviousResolver.Reset();
		if (PreviousCharacter)
		{
			PreviousCharacter->Cancel();
		}
		if (bClosing || RequestRevision != InitializationRevision)
		{
			if (!bClosing && RequestedStage == EInitializationStage::LoadCharacter)
			{
				QueuedInitializationStage = EInitializationStage::LoadCharacter;
				bInitializationRestartQueued = true;
			}
			return;
		}
		InitializationStage = RequestedStage;
	}

	void SAnimGenOfflineAddCharacterDialog::CancelInitialization()
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_CancelCharacterInitialization);
		if (!bClosing)
		{
			TRACE_BOOKMARK(TEXT("AnimGenOffline Dialog cancellation requested Dialog=%p"), this);
		}
		check(IsInGameThread());
		StopCharacterValidation();
		++InitializationRevision;
		bClosing = true;
		bInitializationCancelRequested = true;
		if (bAdvancingInitialization)
		{
			TRACE_BOOKMARK(TEXT("AnimGenOffline Dialog cleanup deferred Dialog=%p"), this);
			return;
		}
		TGuardValue<bool> AdvanceGuard(bAdvancingInitialization, true);
		bInitializing = false;
		FTSTicker::GetCoreTicker().RemoveTicker(InitializationTimer);
		InitializationTimer.Reset();
		if (CharacterPreparationTimer)
		{
			UnRegisterActiveTimer(CharacterPreparationTimer.ToSharedRef());
			CharacterPreparationTimer.Reset();
		}
		if (FavoriteRefreshTimer)
		{
			UnRegisterActiveTimer(FavoriteRefreshTimer.ToSharedRef());
			FavoriteRefreshTimer.Reset();
		}
		if (ThumbnailTimer)
		{
			UnRegisterActiveTimer(ThumbnailTimer.ToSharedRef());
			ThumbnailTimer.Reset();
		}
		CancelFavoriteThumbnails();
		TArray<TSharedPtr<FStreamableHandle>> PreviousHandles = MoveTemp(InitializationLoadHandles);
		if (RetargeterLoadHandle)
		{
			PreviousHandles.Add(MoveTemp(RetargeterLoadHandle));
		}
		PreviousHandles.Append(MoveTemp(RetargeterAuxiliaryLoadHandles));
		RetargeterValidationTask.Reset();
		RetargeterRequiredPaths.Reset();
		bRetargeterLoadRequested = false;
		bRetargeterPreviewsRequested = false;
		PreviousHandles.Reserve(PreviousHandles.Num() + FavoriteItems.Num());
		for (const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem>& Item : FavoriteItems)
		{
			if (Item && Item->ThumbnailLoadHandle)
			{
				PreviousHandles.Add(MoveTemp(Item->ThumbnailLoadHandle));
			}
		}
		TSharedPtr<FAnimGenOfflineCharacterRigResolver> PreviousResolver = MoveTemp(InitializationRigResolver);
		TSharedPtr<FAnimGenOfflinePreparedCharacter> PreviousCharacter = MoveTemp(Options.PreparedCharacter);
		PendingInitializationPaths.Reset();
		RequiredInitializationPaths.Reset();
		bInitializationRestartQueued = false;
		RigPreparedCharacter.Reset();
		for (const TSharedPtr<FStreamableHandle>& Handle : PreviousHandles)
		{
			if (Handle)
			{
				Handle->CancelHandle();
			}
		}
		if (PreviousResolver)
		{
			PreviousResolver->Cancel();
		}
		PreviousResolver.Reset();
		if (PreviousCharacter)
		{
			PreviousCharacter->Cancel();
		}
		TRACE_BOOKMARK(TEXT("AnimGenOffline Dialog cleanup finished Dialog=%p"), this);
	}

	bool SAnimGenOfflineAddCharacterDialog::TickRetargeterValidation()
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_RetargeterValidationTick);
		check(IsInGameThread());
		if (bRetargetersValidated)
		{
			return true;
		}
		if (bValidationRefreshQueued || bValidationSourceRefreshQueued || bInitializationRestartQueued)
		{
			return false;
		}
		const UClass* GeneratorClass = SelectedClass.Get();
		const UAnimGenOfflinePoseGenerator* Generator = GeneratorClass ? Cast<UAnimGenOfflinePoseGenerator>(GeneratorClass->GetDefaultObject(false)) : nullptr;
		const FSoftObjectPath GenerationPath = Generator ? Generator->GetGenerationSkeletalMeshPath() : FSoftObjectPath();
		const FSoftObjectPath OverridePaths[] = {Options.ForwardRetargeterPath, Options.ReverseRetargeterPath};
		const bool bHasOverrides = !OverridePaths[0].IsNull() || !OverridePaths[1].IsNull();
		const auto Finish = [this](ECharacterValidationState State, const FText& Detail)
		{
			RetargeterValidationState = State;
			RetargeterValidationDetail = Detail;
			RetargeterValidationError = State == ECharacterValidationState::Failed ? Detail : FText::GetEmpty();
			bRetargetersValidated = true;
			RetargeterValidationTask.Reset();
			return true;
		};
		if (!HasCharacterSourceSelection())
		{
			return Finish(ECharacterValidationState::NotApplicable, LOCTEXT("RetargetWaitingForCharacter", "Select a character source to validate retargeting."));
		}
		if (!Generator || GenerationPath.IsNull())
		{
			return Finish(bHasOverrides ? ECharacterValidationState::Unverified : ECharacterValidationState::NotApplicable,
				bHasOverrides ? LOCTEXT("RetargetGeneratorMeshUnknown", "Retargeter overrides cannot be verified because the pose generator has no fixed generation mesh.") :
				LOCTEXT("RetargetGeneratorMeshNotRequired", "The selected pose generator does not require retargeting from a fixed generation mesh."));
		}
		if (!bRetargeterLoadRequested)
		{
			bRetargeterLoadRequested = true;
			RetargeterRequiredPaths.Reset(4);
			RetargeterRequiredPaths.Add(GenerationPath);
			if (!Options.SkeletalMeshPath.IsNull())
			{
				RetargeterRequiredPaths.AddUnique(Options.SkeletalMeshPath);
			}
			for (const FSoftObjectPath& Path : OverridePaths)
			{
				if (!Path.IsNull())
				{
					RetargeterRequiredPaths.AddUnique(Path);
				}
			}
			RetargeterLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(RetargeterRequiredPaths);
			return false;
		}
		if (RetargeterLoadHandle && !RetargeterLoadHandle->HasLoadCompleted() && !RetargeterLoadHandle->WasCanceled())
		{
			return false;
		}
		if (!bRetargeterPreviewsRequested)
		{
			bRetargeterPreviewsRequested = true;
			TArray<FSoftObjectPath> PreviewPaths;
			PreviewPaths.Reserve(4);
			for (const FSoftObjectPath& Path : OverridePaths)
			{
				const UIKRetargeter* Retargeter = Cast<UIKRetargeter>(Path.ResolveObject());
				if (!Retargeter)
				{
					continue;
				}
				for (const ERetargetSourceOrTarget Side : {ERetargetSourceOrTarget::Source, ERetargetSourceOrTarget::Target})
				{
					const UIKRigDefinition* Rig = Retargeter->GetIKRig(Side);
					if (Rig && !Rig->PreviewSkeletalMesh.IsNull())
					{
						const FSoftObjectPath PreviewPath = Rig->PreviewSkeletalMesh.ToSoftObjectPath();
						RetargeterRequiredPaths.AddUnique(PreviewPath);
						if (!Rig->PreviewSkeletalMesh.Get())
						{
							PreviewPaths.AddUnique(PreviewPath);
						}
					}
				}
			}
			if (!PreviewPaths.IsEmpty())
			{
				const TSharedPtr<FStreamableHandle> Handle = UAssetManager::GetStreamableManager().RequestAsyncLoad(PreviewPaths);
				if (Handle)
				{
					RetargeterAuxiliaryLoadHandles.Add(Handle);
				}
				return false;
			}
		}
		for (const TSharedPtr<FStreamableHandle>& Handle : RetargeterAuxiliaryLoadHandles)
		{
			if (Handle && !Handle->HasLoadCompleted() && !Handle->WasCanceled())
			{
				return false;
			}
		}
		for (const FSoftObjectPath& Path : RetargeterRequiredPaths)
		{
			const USkeletalMesh* Mesh = Cast<USkeletalMesh>(Path.ResolveObject());
			if (Mesh && Mesh->IsCompiling())
			{
				return false;
			}
		}
		USkeletalMesh* GenerationMesh = Cast<USkeletalMesh>(GenerationPath.ResolveObject());
		USkeletalMesh* CharacterMesh = GetCharacterValidationMesh();
		if (!GenerationMesh || !CharacterMesh)
		{
			return Finish(ECharacterValidationState::Failed, LOCTEXT("RetargetMeshesMissing", "Retargeting cannot be checked because the generation or character skeletal mesh is unavailable. Select valid meshes."));
		}
		if (GenerationMesh->IsCompiling() || CharacterMesh->IsCompiling())
		{
			return false;
		}
		if (!IsValid(GenerationMesh->GetSkeleton()) || !IsValid(CharacterMesh->GetSkeleton()) ||
			GenerationMesh->GetRefSkeleton().GetNum() == 0 || CharacterMesh->GetRefSkeleton().GetNum() == 0)
		{
			return Finish(ECharacterValidationState::Failed, LOCTEXT("RetargetMeshSkeletonMissing", "Retargeting requires a valid skeleton and bones on both the generation and character meshes."));
		}
		if (!RetargeterValidationTask)
		{
			FRetargeterValidationTask::FSnapshot Snapshot;
			Snapshot.GenerationMesh = FRetargeterValidationTask::FMeshSnapshot::Capture(*GenerationMesh);
			Snapshot.CharacterMesh = FRetargeterValidationTask::FMeshSnapshot::Capture(*CharacterMesh);
			Snapshot.Overrides.Reserve(2);
			for (int32 DirectionIndex = 0; DirectionIndex < UE_ARRAY_COUNT(OverridePaths); ++DirectionIndex)
			{
				if (OverridePaths[DirectionIndex].IsNull())
				{
					continue;
				}
				const UIKRetargeter* Retargeter = Cast<UIKRetargeter>(OverridePaths[DirectionIndex].ResolveObject());
				if (!Retargeter)
				{
					return Finish(ECharacterValidationState::Failed, FText::Format(LOCTEXT("RetargetOverrideUnavailable", "Retargeter '{0}' could not be loaded. Select another asset or clear the override."),
						FText::FromString(OverridePaths[DirectionIndex].GetAssetName())));
				}
				Snapshot.Overrides.Add(FRetargeterValidationTask::FOverrideSnapshot::Capture(*Retargeter, DirectionIndex == 1));
			}
			RetargeterValidationTask = MakeUnique<FRetargeterValidationTask>();
			RetargeterValidationTask->Revision = InitializationRevision;
			RetargeterValidationTask->Task.Start([Snapshot = MoveTemp(Snapshot)](const std::atomic<bool>& bCanceled)
			{
				return FRetargeterValidationTask::Compare(Snapshot, bCanceled);
			}, TEXT("AnimGenOffline_RetargetCompatibilityWorker"));
			return false;
		}
		if (RetargeterValidationTask->Revision != InitializationRevision)
		{
			RetargeterValidationTask.Reset();
			return false;
		}
		if (!RetargeterValidationTask->bCompared)
		{
			if (!RetargeterValidationTask->Task.IsReady())
			{
				return false;
			}
			RetargeterValidationTask->Result = RetargeterValidationTask->Task.GetResult();
			RetargeterValidationTask->bCompared = true;
		}
		const FRetargeterValidationTask::FResult& Result = RetargeterValidationTask->Result;
		switch (Result.Failure)
		{
		case FRetargeterValidationTask::EFailure::Skeleton:
			return Finish(ECharacterValidationState::Failed, FText::Format(LOCTEXT("RetargetSkeletonMismatch", "Retargeter '{0}' does not accept '{1}' on its {2} side. Select a retargeter for these skeletons in that direction."),
				FText::FromName(Result.AssetName), FText::FromName(Result.MeshName), Result.bSource ? LOCTEXT("SourceSide", "source") : LOCTEXT("TargetSide", "target")));
		case FRetargeterValidationTask::EFailure::Pelvis:
			return Finish(ECharacterValidationState::Failed, FText::Format(LOCTEXT("RetargetPelvisMissing", "Mesh '{0}' is missing the IK Rig's pelvis or reference skeleton."), FText::FromName(Result.MeshName)));
		case FRetargeterValidationTask::EFailure::Chain:
			return Finish(ECharacterValidationState::Failed, FText::Format(LOCTEXT("RetargetChainMissing", "Mesh '{0}' does not contain the required hierarchy for IK chain '{1}'."), FText::FromName(Result.MeshName), FText::FromName(Result.ChainName)));
		default:
			break;
		}
		while (RetargeterValidationTask->OverrideDirectionIndex < UE_ARRAY_COUNT(OverridePaths))
		{
			const int32 DirectionIndex = RetargeterValidationTask->OverrideDirectionIndex++;
			if (OverridePaths[DirectionIndex].IsNull())
			{
				continue;
			}
			const UIKRetargeter* Retargeter = Cast<UIKRetargeter>(OverridePaths[DirectionIndex].ResolveObject());
			if (!Retargeter)
			{
				return Finish(ECharacterValidationState::Failed, LOCTEXT("RetargetOverrideMissing", "A selected retargeter could not be loaded. Select another asset or clear the override."));
			}
			FText Error;
			if (!ValidateRetargetProcessor(*Retargeter, DirectionIndex == 0 ? *GenerationMesh : *CharacterMesh,
				DirectionIndex == 0 ? *CharacterMesh : *GenerationMesh, Error))
			{
				return Finish(ECharacterValidationState::Failed, Error);
			}
			return false;
		}
		const bool bNeedsAutomatic = OverridePaths[0].IsNull() || OverridePaths[1].IsNull();
		if (!bNeedsAutomatic || Result.bSameSkeletons)
		{
			return Finish(ECharacterValidationState::Passed, bHasOverrides
				? LOCTEXT("RetargetOverridesValid", "The selected retargeters passed hierarchy, processor, and reference pose checks.")
				: LOCTEXT("RetargetNotNeeded", "The generation and character skeletons and reference poses are compatible, so retargeting is not required."));
		}
		FAnimGenOfflineRetargetCache* Cache = FAnimGenOfflineModule::GetRetargetCache();
		if (!Cache)
		{
			return Finish(ECharacterValidationState::Unverified, LOCTEXT("RetargetCacheUnavailable", "Automatic retargeting cannot be verified because the retargeting service is unavailable."));
		}
		bool bBuildComplete = false;
		const FAnimGenOfflineRetargetPair* Pair = Cache->TickBuild(GenerationMesh, CharacterMesh, Generator->GetRetargetChainPatches(), bBuildComplete);
		if (!Pair)
		{
			return Finish(ECharacterValidationState::Failed, LOCTEXT("AutomaticRetargetMeshesUnavailable", "Automatic retargeters could not be built for the selected meshes."));
		}
		if (!bBuildComplete)
		{
			return false;
		}
		if (!Pair->bIsValid)
		{
			return Finish(ECharacterValidationState::Failed, Pair->FailureReason);
		}
		const UIKRetargeter* AutomaticRetargeters[] = {Pair->ForwardRetargeter.Get(), Pair->ReverseRetargeter.Get()};
		if (!RetargeterValidationTask->bAutomaticComparisonStarted)
		{
			FRetargeterValidationTask::FSnapshot Snapshot;
			Snapshot.GenerationMesh = FRetargeterValidationTask::FMeshSnapshot::Capture(*GenerationMesh);
			Snapshot.CharacterMesh = FRetargeterValidationTask::FMeshSnapshot::Capture(*CharacterMesh);
			Snapshot.Overrides.Reserve(2);
			for (int32 DirectionIndex = 0; DirectionIndex < UE_ARRAY_COUNT(AutomaticRetargeters); ++DirectionIndex)
			{
				if (!OverridePaths[DirectionIndex].IsNull())
				{
					continue;
				}
				const UIKRetargeter* Retargeter = AutomaticRetargeters[DirectionIndex];
				if (!Retargeter)
				{
					return Finish(ECharacterValidationState::Failed, LOCTEXT("AutomaticRetargeterMissing", "A required automatic retargeter could not be created."));
				}
				Snapshot.Overrides.Add(FRetargeterValidationTask::FOverrideSnapshot::Capture(*Retargeter, DirectionIndex == 1));
			}
			RetargeterValidationTask->bAutomaticComparisonStarted = true;
			RetargeterValidationTask->bCompared = false;
			RetargeterValidationTask->Task.Start([Snapshot = MoveTemp(Snapshot)](const std::atomic<bool>& bCanceled)
			{
				return FRetargeterValidationTask::Compare(Snapshot, bCanceled);
			}, TEXT("AnimGenOffline_RetargetCompatibilityWorker"));
			return false;
		}
		while (RetargeterValidationTask->AutomaticDirectionIndex < UE_ARRAY_COUNT(AutomaticRetargeters))
		{
			const int32 DirectionIndex = RetargeterValidationTask->AutomaticDirectionIndex++;
			if (!OverridePaths[DirectionIndex].IsNull())
			{
				continue;
			}
			const UIKRetargeter* Retargeter = AutomaticRetargeters[DirectionIndex];
			if (!Retargeter)
			{
				return Finish(ECharacterValidationState::Failed, LOCTEXT("AutomaticRetargeterMissing", "A required automatic retargeter could not be created."));
			}
			FText Error;
			if (!ValidateRetargetProcessor(*Retargeter, DirectionIndex == 0 ? *GenerationMesh : *CharacterMesh,
				DirectionIndex == 0 ? *CharacterMesh : *GenerationMesh, Error))
			{
				return Finish(ECharacterValidationState::Failed, Error);
			}
			return false;
		}
		return Finish(ECharacterValidationState::Passed, LOCTEXT("AutomaticRetargetersValidated", "Automatic retargeters were generated and their required directions passed hierarchy, processor, and reference pose checks."));
	}

	bool SAnimGenOfflineAddCharacterDialog::RequestInitializationAssets(TArray<FSoftObjectPath> Paths)
	{
		PendingInitializationPaths.Reserve(PendingInitializationPaths.Num() + Paths.Num());
		for (const FSoftObjectPath& Path : Paths)
		{
			if (!Path.IsNull() && !Path.ResolveObject())
			{
				PendingInitializationPaths.AddUnique(Path);
			}
		}
		return !PendingInitializationPaths.IsEmpty();
	}

	FText SAnimGenOfflineAddCharacterDialog::GetInitializationStageText() const
	{
		if (!PendingInitializationPaths.IsEmpty())
		{
			return LOCTEXT("LoadingCharacterAssets", "Loading character assets");
		}
		switch (InitializationStage)
		{
		case EInitializationStage::DiscoverFavorites:
			return LOCTEXT("DiscoveringFavorites", "Finding character favorites");
		case EInitializationStage::BuildFavorites:
			return LOCTEXT("BuildingFavorites", "Preparing character favorites");
		case EInitializationStage::LoadCharacter:
		case EInitializationStage::ApplyCharacter:
			return LOCTEXT("PreparingCharacterSource", "Loading and preparing character");
		case EInitializationStage::LoadMeshRecommendation:
		case EInitializationStage::RecommendMainMesh:
			return LOCTEXT("RecommendingMainMesh", "Choosing animation target");
		case EInitializationStage::LoadRetargeters:
		case EInitializationStage::ValidateRetargeters:
			return LOCTEXT("ValidatingRetargeters", "Validating retargeters");
		case EInitializationStage::LoadRigs:
			return LOCTEXT("PreparingCharacterRig", "Finding and validating character controls");
		default:
			return LOCTEXT("FinishingCharacter", "Finishing character setup");
		}
	}

	EVisibility SAnimGenOfflineAddCharacterDialog::GetInitializationProgressVisibility() const
	{
		return bInitializing && InitializationStartTime > 0.0 && FPlatformTime::Seconds() - InitializationStartTime >= 2.0 ?
			EVisibility::Visible : EVisibility::Collapsed;
	}

	bool SAnimGenOfflineAddCharacterDialog::AreInitializationMeshesCompiling() const
	{
		for (const FSoftObjectPath& Path : RequiredInitializationPaths)
		{
			const USkeletalMesh* Mesh = Cast<USkeletalMesh>(Path.ResolveObject());
			if (Mesh && Mesh->IsCompiling())
			{
				return true;
			}
		}
		AActor* PreparedActor = Options.PreparedCharacter ? Options.PreparedCharacter->GetActor() : nullptr;
		if (PreparedActor)
		{
			TInlineComponentArray<USkeletalMeshComponent*> Components;
			PreparedActor->GetComponents(Components, true);
			for (const USkeletalMeshComponent* Component : Components)
			{
				const USkeletalMesh* Mesh = Component ? Component->GetSkeletalMeshAsset() : nullptr;
				if (Mesh && Mesh->IsCompiling())
				{
					return true;
				}
			}
		}
		return false;
	}

	void SAnimGenOfflineAddCharacterDialog::RecordInitializationStageTiming(bool bFinished)
	{
		const double CurrentTime = FPlatformTime::Seconds();
		if (TimedInitializationRevision == InitializationRevision && InitializationStageStartTime > 0.0 &&
			(bFinished || TimedInitializationStage != InitializationStage))
		{
			UE_LOGF(LogAnimGenOfflineCharacterInitialization, Verbose,
				"Character stage '%ls': %.3f seconds elapsed, %.3f seconds active", *TimedInitializationStageText.ToString(),
				CurrentTime - InitializationStageStartTime, InitializationStageActiveSeconds);
		}
		if (TimedInitializationRevision != InitializationRevision || TimedInitializationStage != InitializationStage || bFinished)
		{
			TimedInitializationRevision = InitializationRevision;
			TimedInitializationStage = InitializationStage;
			TimedInitializationStageText = GetInitializationStageText();
			InitializationStageStartTime = bFinished ? 0.0 : CurrentTime;
			InitializationStageActiveSeconds = 0.0;
		}
	}

	bool SAnimGenOfflineAddCharacterDialog::TickInitialization(float DeltaTime)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_CharacterInitializationTick);
		check(IsInGameThread());
		if (bAdvancingInitialization || bAddingCharacter)
		{
			return true;
		}
		if (IsGarbageCollecting())
		{
			return true;
		}
		const double TickStartTime = FPlatformTime::Seconds();
		ApplyQueuedInitialization();
		RecordInitializationStageTiming();
		if (bInitializationRestartQueued && InitializationStage > EInitializationStage::BuildFavorites && !bClosing)
		{
			return true;
		}
		const uint64 TickRevision = InitializationRevision;
		if (bClosing || bInitializationCancelRequested)
		{
			CloseWindow();
			return false;
		}
		EActiveTimerReturnType Result;
		const FText StageText = GetInitializationStageText();
		{
			TGuardValue<bool> AdvanceGuard(bAdvancingInitialization, true);
			for (int32 StepIndex = 0; StepIndex < 16; ++StepIndex)
			{
				const EInitializationStage PreviousStage = InitializationStage;
				const double StepStartTime = FPlatformTime::Seconds();
				Result = InitializeOnTick(StepStartTime, DeltaTime);
				InitializationStageActiveSeconds += FPlatformTime::Seconds() - StepStartTime;
				RecordInitializationStageTiming(Result == EActiveTimerReturnType::Stop);
				// Discovery flows straight into building the cards, so when it is quick the favorites paint on the first tick.
				const bool bStepsChain = PreviousStage == EInitializationStage::DiscoverFavorites || PreviousStage >= EInitializationStage::LoadRigs;
				if (Result == EActiveTimerReturnType::Stop || bClosing || bInitializationCancelRequested ||
					!bStepsChain || PreviousStage == InitializationStage || TickRevision != InitializationRevision || bInitializationRestartQueued ||
					!PendingInitializationPaths.IsEmpty() || FPlatformTime::Seconds() - TickStartTime >= 0.002)
				{
					break;
				}
			}
		}
		if (Result == EActiveTimerReturnType::Stop && !bClosing)
		{
			TickCharacterValidation(DeltaTime);
		}
		const double TickSeconds = FPlatformTime::Seconds() - TickStartTime;
		UE_CLOGF(TickSeconds > 0.1, LogAnimGenOfflineCharacterInitialization, Verbose,
			"Character preparation step '%ls' took %.3f seconds", *StageText.ToString(), TickSeconds);
		if (bClosing || bInitializationCancelRequested)
		{
			CloseWindow();
			return false;
		}
		if (TickRevision != InitializationRevision || bInitializationRestartQueued)
		{
			bInitializing = true;
			return true;
		}
		if (Result == EActiveTimerReturnType::Stop)
		{
			InitializationTimer.Reset();
			if (bClosing || bInitializationCancelRequested)
			{
				CloseWindow();
			}
			return false;
		}
		return true;
	}

	EActiveTimerReturnType SAnimGenOfflineAddCharacterDialog::InitializeOnTick(double CurrentTime, float DeltaTime)
	{
		check(IsInGameThread());
		if (bClosing || !bInitializing)
		{
			return EActiveTimerReturnType::Stop;
		}
		for (const TSharedPtr<FStreamableHandle>& Handle : InitializationLoadHandles)
		{
			if (Handle && !Handle->HasLoadCompleted() && !Handle->WasCanceled())
			{
				return EActiveTimerReturnType::Continue;
			}
		}
		if (InitializationLoadStartTime > 0.0)
		{
			UE_LOGF(LogAnimGenOfflineCharacterInitialization, Verbose,
				"Loaded character asset batch (%d assets) in %.3f seconds", NumInitializationLoadingAssets,
				FPlatformTime::Seconds() - InitializationLoadStartTime);
			InitializationLoadStartTime = 0.0;
		}
		if (!PendingInitializationPaths.IsEmpty())
		{
			PendingInitializationPaths.RemoveAll([](const FSoftObjectPath& Path)
			{
				return Path.ResolveObject() != nullptr;
			});
			if (!PendingInitializationPaths.IsEmpty())
			{
				InitializationLoadStartTime = FPlatformTime::Seconds();
				NumInitializationLoadingAssets = PendingInitializationPaths.Num();
				const TSharedPtr<FStreamableHandle> Handle = UAssetManager::GetStreamableManager().RequestAsyncLoad(PendingInitializationPaths);
				if (Handle)
				{
					InitializationLoadHandles.Add(Handle);
				}
			}
			PendingInitializationPaths.Reset();
			return EActiveTimerReturnType::Continue;
		}
		if (bInitializationRestartQueued && InitializationStage > EInitializationStage::BuildFavorites)
		{
			return EActiveTimerReturnType::Continue;
		}
		switch (InitializationStage)
		{
		case EInitializationStage::DiscoverFavorites:
		{
			IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
			if (Registry.IsLoadingAssets())
			{
				return EActiveTimerReturnType::Continue;
			}
			TArray<FAssetData> Assets;
			Registry.GetAssetsByPath(FAnimGenOfflineCharacterFavoriteStore::GetProjectFavoritePackagePath(), Assets, true);
			Registry.GetAssetsByPath(FAnimGenOfflineCharacterFavoriteStore::GetLegacyProjectFavoritePackagePath(), Assets, true);
			TArray<FSoftObjectPath> Paths;
			Paths.Reserve(Assets.Num());
			for (const FAssetData& Asset : Assets)
			{
				FAnimGenOfflineCharacterFavorite Favorite;
				if (Asset.AssetClassPath == UAnimGenOfflineCharacterFavoriteAsset::StaticClass()->GetClassPathName() &&
					!UAnimGenOfflineCharacterFavoriteAsset::ReadRegistryFavorite(Asset, Favorite))
				{
					Paths.Add(Asset.GetSoftObjectPath());
				}
			}
			InitializationStage = EInitializationStage::BuildFavorites;
			if (RequestInitializationAssets(Paths))
			{
				// A legacy favorite can pull a whole character in with it, so show the others and their thumbnails meanwhile.
				LoadFavoriteStore(Paths);
				BuildFavoriteItems();
			}
			break;
		}
		case EInitializationStage::BuildFavorites:
		{
			const TSharedPtr<FAnimGenOfflineCharacterFavoriteItem> PreviousSelection = SelectedFavorite;
			LoadFavoriteStore();
			BuildFavoriteItems();
			RestoreFavoriteTileSelection(PreviousSelection);
			InitializationStage = EInitializationStage::LoadCharacter;
			break;
		}
		case EInitializationStage::LoadCharacter:
		{
			InitializationRigResolver.Reset();
			ResolvedControlRigAssetPath.Reset();
			CompatibleControlRigAssets.Reset();
			CharacterRigStatus = FText::GetEmpty();
			bCharacterRigResolved = false;
			InitialCharacterSettings = RememberedCharacterSettings;
			InitialSettingsFavoriteId = RememberedFavoriteId;
			InitialSourceMode = RememberedCharacterSourceMode == EAnimGenOfflineCharacterSourceMode::LevelActor ?
				EAnimGenOfflineCharacterSourceMode::Blueprint : RememberedCharacterSourceMode;
			if (FavoriteStore && !bUserRequestedInitialization)
			{
				for (const FAnimGenOfflineStoredCharacterFavorite& Entry : FavoriteStore->GetFavorites())
				{
					if (Entry.Favorite.FavoriteId == PendingInitialFavoriteId)
					{
						InitialCharacterSettings = Entry.Favorite.Settings;
						InitialSettingsFavoriteId = PendingInitialFavoriteId;
						InitialSourceMode = InitialCharacterSettings.Source == EAnimGenOfflineCharacterSource::SkeletalMesh ?
							EAnimGenOfflineCharacterSourceMode::SkeletalMesh : EAnimGenOfflineCharacterSourceMode::Blueprint;
						break;
					}
				}
			}
			const bool bHasInitialGenerator = NormalizePoseGeneratorSettings(InitialCharacterSettings).IsValid();
			TArray<FSoftObjectPath> Paths;
			Paths.Reserve(4);
			if (InitialCharacterSettings.Source != EAnimGenOfflineCharacterSource::SkeletalMesh)
			{
				Paths.Add(InitialCharacterSettings.ActorClassPath);
			}
			else
			{
				Paths.Add(InitialCharacterSettings.SkeletalMeshPath);
			}
			if (bHasInitialGenerator)
			{
				Paths.Add(InitialCharacterSettings.PoseGeneratorClass);
			}
			RequiredInitializationPaths = Paths;
			InitializationStage = EInitializationStage::ApplyCharacter;
			RequestInitializationAssets(MoveTemp(Paths));
			break;
		}
		case EInitializationStage::ApplyCharacter:
		{
			if (AreInitializationMeshesCompiling())
			{
				return EActiveTimerReturnType::Continue;
			}
			const bool bLoadFailed = RequiredInitializationPaths.ContainsByPredicate([](const FSoftObjectPath& Path)
			{
				return !Path.IsNull() && !Path.ResolveObject();
			});
			if (bLoadFailed)
			{
				CharacterSourceError = LOCTEXT("InitialAssetLoadFailed", "Some saved character assets could not be loaded. Select a character source to continue.");
				InitializationStage = EInitializationStage::Finish;
				break;
			}
			const uint64 PreparationRequestRevision = InitializationRevision;
			if (!bUserRequestedInitialization)
			{
				{
					TGuardValue<bool> ApplyingGuard(bApplyingCharacterSettings, true);
					SelectedFavorite.Reset();
					if (FavoriteTileView)
					{
						FavoriteTileView->ClearSelection();
					}
					SelectInitialFavorite(PendingInitialFavoriteId);
				}
				Options.CharacterFavoriteId = InitialSettingsFavoriteId;
				ApplyCharacterSettings(InitialCharacterSettings);
				CharacterSourceMode = InitialSourceMode;
				EnsureBlueprintSourcePicker();
			}
			ApplyPreparedCharacterSource();
			if (bClosing || PreparationRequestRevision != InitializationRevision)
			{
				return EActiveTimerReturnType::Continue;
			}
			InitializationStage = EInitializationStage::LoadMeshRecommendation;
			break;
		}
		case EInitializationStage::LoadMeshRecommendation:
		{
			TArray<FSoftObjectPath> Paths;
			if (Options.PreparedCharacter && Options.PreparedCharacter->GetMeshChoices().Num() > 1)
			{
				UClass* GeneratorClass = SelectedClass.Get();
				const UAnimGenOfflinePoseGenerator* Generator = GeneratorClass ? GeneratorClass->GetDefaultObject<UAnimGenOfflinePoseGenerator>() : nullptr;
				if (Generator)
				{
					Paths.Add(Generator->GetGenerationSkeletalMeshPath());
				}
			}
			RequiredInitializationPaths = Paths;
			InitializationStage = EInitializationStage::RecommendMainMesh;
			RequestInitializationAssets(MoveTemp(Paths));
			break;
		}
		case EInitializationStage::RecommendMainMesh:
			if (AreInitializationMeshesCompiling())
			{
				return EActiveTimerReturnType::Continue;
			}
			RefreshCharacterMeshChoices();
			InitializationStage = EInitializationStage::LoadRigs;
			break;
		case EInitializationStage::LoadRigs:
		{
			if (AreInitializationMeshesCompiling())
			{
				return EActiveTimerReturnType::Continue;
			}
			if (Options.PreparedCharacter && Options.PreparedCharacter->GetState() == EAnimGenOfflinePreparationState::Pending)
			{
				const uint64 PreparationRequestRevision = InitializationRevision;
				const TSharedPtr<FAnimGenOfflinePreparedCharacter> PreparedCharacter = Options.PreparedCharacter;
				if (!PreparedCharacter)
				{
					return EActiveTimerReturnType::Continue;
				}
				PreparedCharacter->Refresh();
				if (bClosing || PreparationRequestRevision != InitializationRevision || PreparedCharacter != Options.PreparedCharacter)
				{
					return EActiveTimerReturnType::Continue;
				}
				if (PreparedCharacter->GetState() == EAnimGenOfflinePreparationState::Pending)
				{
					return EActiveTimerReturnType::Continue;
				}
				if (CharacterPreparationTimer)
				{
					UnRegisterActiveTimer(CharacterPreparationTimer.ToSharedRef());
					CharacterPreparationTimer.Reset();
				}
				RefreshCharacterMeshChoices();
				InitializationStage = EInitializationStage::LoadMeshRecommendation;
				return EActiveTimerReturnType::Continue;
			}
			TickRetargeterValidation();
			if (!Options.bSetupLayeredControlRig || !IsCharacterSourceReady())
			{
				InitializationStage = EInitializationStage::LoadRetargeters;
				break;
			}
			if (!InitializationRigResolver)
			{
				RigPreparedCharacter = Options.PreparedCharacter;
				RigPreparationRevision = Options.PreparedCharacter ? Options.PreparedCharacter->GetPreparationRevision() : 0;
				InitializationRigResolver = MakeShared<FAnimGenOfflineCharacterRigResolver>(CaptureCharacterSettings(), GetPreparedCharacterActor(), true);
				return EActiveTimerReturnType::Continue;
			}
			const uint64 RigRequestRevision = InitializationRevision;
			InitializationRigResolver->Tick();
			if (bClosing || RigRequestRevision != InitializationRevision || bInitializationRestartQueued)
			{
				return EActiveTimerReturnType::Continue;
			}
			if (!InitializationRigResolver->IsComplete())
			{
				return EActiveTimerReturnType::Continue;
			}
			const TSharedPtr<FAnimGenOfflinePreparedCharacter> PreparedForRig = RigPreparedCharacter.Pin();
			if (PreparedForRig != Options.PreparedCharacter || (PreparedForRig && PreparedForRig->GetPreparationRevision() != RigPreparationRevision))
			{
				QueueCharacterInitialization(EInitializationStage::LoadRigs);
				return EActiveTimerReturnType::Continue;
			}
			ResolvedControlRigAssetPath = InitializationRigResolver->GetResolvedRig();
			CompatibleControlRigAssets = InitializationRigResolver->GetCandidates();
			bCharacterRigResolved = InitializationRigResolver->IsSuccessful();
			if (!bCharacterRigResolved)
			{
				CharacterRigStatus = InitializationRigResolver->GetError();
			}
			else if (!ResolvedControlRigAssetPath.IsNull())
			{
				CharacterRigStatus = FText::Format(LOCTEXT("ResolvedCharacterRig", "Control Rig: {0}. Backwards Solve is supported."),
					FText::FromString(ResolvedControlRigAssetPath.GetAssetName()));
			}
			else
			{
				CharacterRigStatus = Options.RigSelection == EAnimGenOfflineRigSelection::Auto
					? LOCTEXT("AutomaticFKFallback", "No compatible character Control Rig was found. Auto will use FK bone controls. FK supports Backwards Solve. Select Manual Asset for a character rig with IK controls.")
					: LOCTEXT("ExplicitFKControls", "FK bone controls support Backwards Solve. Select Manual Asset for a character rig with IK controls.");
			}
			const TSharedPtr<ISequencer> Sequencer = FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer();
			ApplyControlRigReferenceRules(Sequencer.IsValid() ? Sequencer->GetFocusedMovieSceneSequence() : nullptr);
			InitializationStage = EInitializationStage::LoadRetargeters;
			break;
		}
		case EInitializationStage::LoadRetargeters:
			InitializationStage = EInitializationStage::ValidateRetargeters;
			break;
		case EInitializationStage::ValidateRetargeters:
			if (!TickRetargeterValidation())
			{
				return EActiveTimerReturnType::Continue;
			}
			InitializationStage = EInitializationStage::Finish;
			break;
		case EInitializationStage::Finish:
			bInitializing = false;
			InitializationLoadHandles.Reset();
			RetargeterLoadHandle.Reset();
			RetargeterAuxiliaryLoadHandles.Reset();
			RetargeterRequiredPaths.Reset();
			RefreshFavoriteSourceControlStatus();
			UE_LOGF(LogAnimGenOfflineCharacterInitialization, Log, "Character initialization completed in %.3f seconds", FPlatformTime::Seconds() - InitializationStartTime);
			return EActiveTimerReturnType::Stop;
		}
		return EActiveTimerReturnType::Continue;
	}
}

#undef LOCTEXT_NAMESPACE
