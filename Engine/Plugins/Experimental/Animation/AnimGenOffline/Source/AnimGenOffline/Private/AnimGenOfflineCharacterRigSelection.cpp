// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineCharacterRigSelection.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "AnimGenOfflineCharacterFavorite.h"
#include "AnimGenOfflineCharacterSource.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "GameFramework/Actor.h"
#include "Modules/ModuleManager.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineLog.h"
#include "HAL/PlatformTime.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/ARFilter.h"
#include "Animation/Skeleton.h"
#include "Components/SkeletalMeshComponent.h"
#include "ControlRigBlueprintLegacy.h"
#include "ControlRigEditorAsset.h"
#include "ControlRigRuntimeAsset.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "Containers/Set.h"
#include "Rigs/RigModuleDefines.h"
#include "UObject/WeakObjectPtr.h"
#include "Misc/PackageName.h"
#include "Internationalization/Text.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineCharacterRigSelection"

namespace UE::AnimGenOffline
{
	struct FCharacterRigMetadataCandidate
	{
		FSoftObjectPath Path;
		int32 Priority = 0;
	};

	static FString GetRegisteredSkeletonPath(IAssetRegistry& Registry, const FSoftObjectPath& MeshPath)
	{
		const FAssetData MeshData = Registry.GetAssetByObjectPath(MeshPath);
		return FPackageName::ExportTextPathToObjectPath(MeshData.GetTagValueRef<FString>("Skeleton"));
	}

	static void GatherMetadataRigCandidates(IAssetRegistry& Registry, const FString& MeshPath, const FString& SkeletonPath,
		TArray<FCharacterRigMetadataCandidate>& OutCandidates)
	{
		FARFilter Filter;
		Filter.ClassPaths = {UControlRigBlueprint::StaticClass()->GetClassPathName(), UControlRigEditorAsset::StaticClass()->GetClassPathName(), UControlRigRuntimeAsset::StaticClass()->GetClassPathName()};
		Filter.bRecursiveClasses = true;
		TArray<FAssetData> Assets;
		Registry.GetAssets(Filter, Assets);
		OutCandidates.Reserve(Assets.Num());
		for (const FAssetData& Asset : Assets)
		{
			const FString PreviewMesh = FPackageName::ExportTextPathToObjectPath(Asset.GetTagValueRef<FString>("PreviewSkeletalMesh"));
			const FString HierarchyImport = FPackageName::ExportTextPathToObjectPath(Asset.GetTagValueRef<FString>("SourceHierarchyImport"));
			int32 Priority = !MeshPath.IsEmpty() && (PreviewMesh == MeshPath || HierarchyImport == MeshPath) ? 2 : 0;
			if (Priority == 0 && !SkeletonPath.IsEmpty())
			{
				FString PreviewSkeleton = FPackageName::ExportTextPathToObjectPath(Asset.GetTagValueRef<FString>("PreviewSkeleton"));
				if (PreviewSkeleton.IsEmpty() && !PreviewMesh.IsEmpty())
				{
					PreviewSkeleton = GetRegisteredSkeletonPath(Registry, FSoftObjectPath(PreviewMesh));
				}
				if (PreviewSkeleton == SkeletonPath || HierarchyImport == SkeletonPath)
				{
					Priority = 1;
				}
			}
			if (Priority > 0)
			{
				OutCandidates.Add({Asset.GetSoftObjectPath(), Priority});
			}
		}
	}

	void GatherCharacterControlRigLoadPaths(const FAnimGenOfflineCharacterSettings& Settings, AActor* Actor, TArray<FSoftObjectPath>& OutPaths)
	{
		if (!Settings.bSetupLayeredControlRig || Settings.RigSelection == EAnimGenOfflineRigSelection::FK)
		{
			return;
		}
		if (Settings.RigSelection != EAnimGenOfflineRigSelection::Auto)
		{
			if (!Settings.ControlRigAssetPath.IsNull())
			{
				OutPaths.AddUnique(Settings.ControlRigAssetPath);
			}
			return;
		}
		const USkeletalMeshComponent* Component = Actor ? Settings.MainMesh.ResolveComponent(*Actor) : nullptr;
		const USkeletalMesh* Mesh = Component ? Component->GetSkeletalMeshAsset() : Cast<USkeletalMesh>(Settings.SkeletalMeshPath.ResolveObject());
		const FSoftObjectPath MeshPath = Mesh ? FSoftObjectPath(Mesh) : Settings.SkeletalMeshPath;
		if (MeshPath.IsNull())
		{
			return;
		}
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		const USkeleton* Skeleton = Mesh ? Mesh->GetSkeleton() : nullptr;
		const FString SkeletonPath = Skeleton ? Skeleton->GetPathName() : GetRegisteredSkeletonPath(Registry, MeshPath);
		UClass* GeneratorClass = Settings.PoseGeneratorClass.ResolveClass();
		const UAnimGenOfflinePoseGenerator* Generator = GeneratorClass ? Cast<UAnimGenOfflinePoseGenerator>(GeneratorClass->GetDefaultObject(false)) : nullptr;
		if (Generator)
		{
			const FSoftObjectPath GeneratorRig = Generator->GetControlRigAssetPath();
			const FSoftObjectPath GenerationMeshPath = Generator->GetGenerationSkeletalMeshPath();
			if (!GeneratorRig.IsNull() && !GenerationMeshPath.IsNull())
			{
				const USkeletalMesh* GenerationMesh = Cast<USkeletalMesh>(GenerationMeshPath.ResolveObject());
				const USkeleton* GenerationSkeleton = GenerationMesh ? GenerationMesh->GetSkeleton() : nullptr;
				const FString GenerationSkeletonPath = GenerationSkeleton ? GenerationSkeleton->GetPathName() : GetRegisteredSkeletonPath(Registry, GenerationMeshPath);
				if (GenerationMeshPath == MeshPath || (!SkeletonPath.IsEmpty() && GenerationSkeletonPath == SkeletonPath))
				{
					OutPaths.AddUnique(GeneratorRig);
				}
			}
		}
		TArray<FCharacterRigMetadataCandidate> Candidates;
		GatherMetadataRigCandidates(Registry, MeshPath.ToString(), SkeletonPath, Candidates);
		OutPaths.Reserve(OutPaths.Num() + Candidates.Num());
		for (const FCharacterRigMetadataCandidate& Candidate : Candidates)
		{
			OutPaths.AddUnique(Candidate.Path);
		}
	}

	bool ResolveCharacterControlRig(const FAnimGenOfflineCharacterSettings& Settings, AActor* Actor, FSoftObjectPath& OutRig, FText& OutError, TArray<FSoftObjectPath>* OutCandidates, bool bAllowSynchronousLoads)
	{
		OutRig.Reset();
		OutError = FText::GetEmpty();
		if (OutCandidates)
		{
			OutCandidates->Reset();
		}
		if (Settings.RigSelection == EAnimGenOfflineRigSelection::FK)
		{
			return true;
		}
		USkeletalMeshComponent* Component = Actor ? Settings.MainMesh.ResolveComponent(*Actor) : nullptr;
		USkeletalMesh* Mesh = Component ? Component->GetSkeletalMeshAsset() : Cast<USkeletalMesh>(bAllowSynchronousLoads ? Settings.SkeletalMeshPath.TryLoad() : Settings.SkeletalMeshPath.ResolveObject());
		if (!Mesh)
		{
			OutError = LOCTEXT("RigNeedsMesh", "Select a valid Main Mesh before choosing a Control Rig.");
			return false;
		}
		if (Settings.RigSelection != EAnimGenOfflineRigSelection::Auto)
		{
			if (Settings.RigSelection == EAnimGenOfflineRigSelection::Explicit && Settings.ControlRigAssetPath.IsNull())
			{
				OutError = LOCTEXT("ExplicitRigRequired", "Select a Control Rig asset, or choose Auto or FK.");
				return false;
			}
			OutRig = Settings.ControlRigAssetPath;
			if (!bAllowSynchronousLoads && !OutRig.IsNull() && !OutRig.ResolveObject())
			{
				OutError = LOCTEXT("RigNotPreloaded", "The selected Control Rig could not be loaded. Select another rig or use FK bone controls.");
				return false;
			}
			return FAnimGenOfflineControlRigAuthoring::ValidateRigForMesh(OutRig, *Mesh, OutError);
		}
		UClass* GeneratorClass = bAllowSynchronousLoads ? Settings.PoseGeneratorClass.TryLoadClass<UAnimGenOfflinePoseGenerator>() : Settings.PoseGeneratorClass.ResolveClass();
		const UAnimGenOfflinePoseGenerator* Generator = GeneratorClass ? GeneratorClass->GetDefaultObject<UAnimGenOfflinePoseGenerator>() : nullptr;
		const FSoftObjectPath GeneratorRig = Generator ? Generator->GetControlRigAssetPath() : FSoftObjectPath();
		const FSoftObjectPath GenerationMeshPath = Generator ? Generator->GetGenerationSkeletalMeshPath() : FSoftObjectPath();
		const USkeletalMesh* GenerationMesh = GeneratorRig.IsNull() ? nullptr : Cast<USkeletalMesh>(bAllowSynchronousLoads ? GenerationMeshPath.TryLoad() : GenerationMeshPath.ResolveObject());
		const bool bMatchesGeneratorMesh = GenerationMesh && (GenerationMesh == Mesh ||
			(GenerationMesh->GetSkeleton() && GenerationMesh->GetSkeleton() == Mesh->GetSkeleton()));
		FText ValidationError;
		if (bMatchesGeneratorMesh && !GeneratorRig.IsNull() && (bAllowSynchronousLoads || GeneratorRig.ResolveObject()) && FAnimGenOfflineControlRigAuthoring::ValidateRigForMesh(GeneratorRig, *Mesh, ValidationError))
		{
			OutRig = GeneratorRig;
			return true;
		}
		USkeleton* Skeleton = Mesh->GetSkeleton();
		if (!Skeleton)
		{
			return true;
		}
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		TArray<FCharacterRigMetadataCandidate> MetadataCandidates;
		GatherMetadataRigCandidates(Registry, Mesh->GetPathName(), Skeleton->GetPathName(), MetadataCandidates);
		TArray<FSoftObjectPath, TInlineAllocator<4>> Candidates;
		int32 BestPriority = 0;
		for (const FCharacterRigMetadataCandidate& Candidate : MetadataCandidates)
		{
			if (Candidate.Priority < BestPriority || (!bAllowSynchronousLoads && !Candidate.Path.ResolveObject()))
			{
				continue;
			}
			FText CandidateError;
			if (!FAnimGenOfflineControlRigAuthoring::ValidateRigForMesh(Candidate.Path, *Mesh, CandidateError))
			{
				continue;
			}
			if (Candidate.Priority > BestPriority)
			{
				Candidates.Reset();
				BestPriority = Candidate.Priority;
			}
			Candidates.AddUnique(Candidate.Path);
		}
		if (OutCandidates)
		{
			OutCandidates->Append(Candidates);
		}
		if (Candidates.Num() > 1)
		{
			OutError = LOCTEXT("AmbiguousAutomaticRig", "Several compatible Control Rigs match Main Mesh. Choose one from the Control Rig menu or select an asset.");
			return false;
		}
		OutRig = Candidates.IsEmpty() ? FSoftObjectPath() : Candidates[0];
		return true;
	}

	static void GatherControlRigLoadOrder(
		IAssetRegistry& Registry,
		const FSoftObjectPath& RigPath,
		TSet<FSoftObjectPath>& VisitedPaths,
		TArray<FSoftObjectPath>& OutPaths)
	{
		if (RigPath.IsNull())
		{
			return;
		}
		FAssetData Asset = Registry.GetAssetByObjectPath(RigPath);
		if (!Asset.IsValid())
		{
			FString AssetName = RigPath.GetAssetName();
			if (AssetName.RemoveFromEnd(TEXT("_C")))
			{
				Asset = Registry.GetAssetByObjectPath(FSoftObjectPath(RigPath.GetLongPackageName() + TEXT(".") + AssetName));
			}
		}
		const FSoftObjectPath AssetPath = Asset.IsValid() ? Asset.GetSoftObjectPath() : RigPath;
		if (VisitedPaths.Contains(AssetPath))
		{
			return;
		}
		VisitedPaths.Add(AssetPath);
		const FString ModuleData = Asset.GetTagValueRef<FString>("ModuleReferenceData");
		if (!ModuleData.IsEmpty())
		{
			const FArrayProperty* ModuleProperty = FindFProperty<FArrayProperty>(UControlRigRuntimeAsset::StaticClass(), "ModuleReferenceData");
			TArray<FModuleReferenceData> Modules;
			if (ModuleProperty && ModuleProperty->ImportText_Direct(*ModuleData, &Modules, nullptr, PPF_UseDeprecatedProperties))
			{
				for (const FModuleReferenceData& Module : Modules)
				{
					const FSoftObjectPath ModulePath = Module.ReferencedModuleAsset.ToSoftObjectPath();
					GatherControlRigLoadOrder(Registry, ModulePath.IsNull() ? Module.ReferencedModule_DEPRECATED : ModulePath, VisitedPaths, OutPaths);
				}
			}
		}
		OutPaths.Add(AssetPath);
	}

	void GatherControlRigLoadOrder(const TArray<FSoftObjectPath>& RigPaths, TArray<FSoftObjectPath>& OutPaths)
	{
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		TSet<FSoftObjectPath> VisitedPaths;
		VisitedPaths.Reserve(RigPaths.Num() + OutPaths.Num());
		VisitedPaths.Append(OutPaths);
		for (const FSoftObjectPath& RigPath : RigPaths)
		{
			GatherControlRigLoadOrder(Registry, RigPath, VisitedPaths, OutPaths);
		}
	}

	struct FAnimGenOfflineCharacterRigResolver::FImplementation
	{
		enum class ETier : int32
		{
			Generator,
			ExactMesh,
			Skeleton,
			Explicit,
			Count
		};

		FImplementation(const FAnimGenOfflineCharacterSettings& InSettings, AActor* InActor, bool bInRunAsync)
			: Settings(InSettings), Actor(InActor), bRequiresActor(InActor != nullptr), bRunAsync(bInRunAsync)
		{
			Handles.Reserve(8);
			LoadedAssets.Reserve(8);
			ValidCandidates.Reserve(4);
			CompletedValidators.Reserve(4);
			RequestedPaths.Reserve(8);
		}

		~FImplementation()
		{
			Cancel();
		}

		void Cancel()
		{
			for (const TSharedPtr<FStreamableHandle>& Handle : Handles)
			{
				if (Handle)
				{
					Handle->CancelHandle();
				}
			}
			if (CompatibilityValidator)
			{
				CompatibilityValidator->Cancel();
				CompatibilityValidator.Reset();
			}
			CompletedValidators.Reset();
			ExplicitValidator.Reset();
			PendingHandle.Reset();
			PendingLoadPath.Reset();
			Handles.Reset();
			LoadedAssets.Reset();
			Mesh.Reset();
			bComplete = true;
			bSuccessful = false;
			ResolvedRig.Reset();
			ValidCandidates.Reset();
			Error = LOCTEXT("RigResolutionCanceled", "Control Rig preparation was canceled.");
		}

		bool RequestAsset(const FSoftObjectPath& Path)
		{
			IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
			if (Path.IsNull() || !Registry.GetAssetByObjectPath(Path).IsValid())
			{
				return false;
			}
			const TSharedPtr<FStreamableHandle> Handle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Path);
			if (!Handle)
			{
				return false;
			}
			PendingHandle = Handle;
			Handles.Add(Handle);
			RequestedPaths.Add(Path);
			return true;
		}

		void DiscoverCandidates()
		{
			USkeletalMesh* TargetMesh = Mesh.Get();
			if (!TargetMesh || TargetMesh->IsCompiling())
			{
				return;
			}
			IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
			if (Registry.IsLoadingAssets())
			{
				return;
			}
			if (Settings.RigSelection != EAnimGenOfflineRigSelection::Auto)
			{
				Tier = ETier::Explicit;
				if (!Settings.ControlRigAssetPath.IsNull())
				{
					TierCandidates[static_cast<int32>(Tier)].Add(Settings.ControlRigAssetPath);
				}
				bDiscovered = true;
				return;
			}
			const FSoftObjectPath MeshPath(TargetMesh);
			const USkeleton* Skeleton = TargetMesh->GetSkeleton();
			const FString SkeletonPath = Skeleton ? Skeleton->GetPathName() : FString();
			UClass* GeneratorClass = Settings.PoseGeneratorClass.ResolveClass();
			const UAnimGenOfflinePoseGenerator* Generator = GeneratorClass ? Cast<UAnimGenOfflinePoseGenerator>(GeneratorClass->GetDefaultObject(false)) : nullptr;
			if (Generator)
			{
				const FSoftObjectPath GeneratorRig = Generator->GetControlRigAssetPath();
				const FSoftObjectPath GenerationMeshPath = Generator->GetGenerationSkeletalMeshPath();
				if (!GeneratorRig.IsNull() && !GenerationMeshPath.IsNull())
				{
					const USkeletalMesh* GenerationMesh = Cast<USkeletalMesh>(GenerationMeshPath.ResolveObject());
					const USkeleton* GenerationSkeleton = GenerationMesh && !GenerationMesh->IsCompiling() ? GenerationMesh->GetSkeleton() : nullptr;
					const FString GenerationSkeletonPath = GenerationSkeleton ? GenerationSkeleton->GetPathName() : GetRegisteredSkeletonPath(Registry, GenerationMeshPath);
					if (GenerationMeshPath == MeshPath || (!SkeletonPath.IsEmpty() && GenerationSkeletonPath == SkeletonPath))
					{
						TierCandidates[static_cast<int32>(ETier::Generator)].Add(GeneratorRig);
					}
				}
			}
			bDiscovered = true;
		}

		void DiscoverMetadataCandidates()
		{
			const USkeletalMesh* TargetMesh = Mesh.Get();
			if (!TargetMesh || TargetMesh->IsCompiling())
			{
				return;
			}
			IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
			if (Registry.IsLoadingAssets())
			{
				return;
			}
			const USkeleton* Skeleton = TargetMesh->GetSkeleton();
			TArray<FCharacterRigMetadataCandidate> MetadataCandidates;
			GatherMetadataRigCandidates(Registry, TargetMesh->GetPathName(), Skeleton ? Skeleton->GetPathName() : FString(), MetadataCandidates);
			TierCandidates[static_cast<int32>(ETier::ExactMesh)].Reserve(MetadataCandidates.Num());
			TierCandidates[static_cast<int32>(ETier::Skeleton)].Reserve(MetadataCandidates.Num());
			for (const FCharacterRigMetadataCandidate& Candidate : MetadataCandidates)
			{
				const ETier CandidateTier = Candidate.Priority == 2 ? ETier::ExactMesh : ETier::Skeleton;
				TierCandidates[static_cast<int32>(CandidateTier)].AddUnique(Candidate.Path);
			}
			int32 NumCandidates = 0;
			for (const TArray<FSoftObjectPath>& Candidates : TierCandidates)
			{
				NumCandidates += Candidates.Num();
			}
			Handles.Reserve(Handles.Num() + NumCandidates);
			LoadedAssets.Reserve(NumCandidates);
			ValidCandidates.Reserve(NumCandidates);
			CompletedValidators.Reserve(NumCandidates);
			RequestedPaths.Reserve(RequestedPaths.Num() + NumCandidates);
			bMetadataDiscovered = true;
		}

		void FinishTier()
		{
			for (int32 ValidatorIndex = 0; ValidatorIndex < CompletedValidators.Num(); ++ValidatorIndex)
			{
				FAnimGenOfflineControlRigCompatibilityValidator* Validator = CompletedValidators[ValidatorIndex].Get();
				if (!Validator)
				{
					continue;
				}
				Validator->Tick();
				if (!Validator->IsSuccessful())
				{
					MetadataError = FText::Format(LOCTEXT("RigCandidateChanged", "Control Rig {0}: {1}"),
						FText::FromString(ValidCandidates[ValidatorIndex].ToString()), Validator->GetError());
					break;
				}
			}
			if (!MetadataError.IsEmpty())
			{
				bComplete = true;
				Error = MetadataError;
				return;
			}
			if (!ValidCandidates.IsEmpty())
			{
				bComplete = true;
				bSuccessful = ValidCandidates.Num() == 1;
				if (bSuccessful)
				{
					ResolvedRig = ValidCandidates[0];
					Error = FText::GetEmpty();
				}
				else
				{
					Error = LOCTEXT("AmbiguousAutomaticRig", "Several compatible Control Rigs match Main Mesh. Choose one from the Control Rig menu or select an asset.");
				}
				return;
			}
			if (Tier == ETier::Explicit)
			{
				bComplete = true;
				bSuccessful = Settings.RigSelection == EAnimGenOfflineRigSelection::Legacy && Settings.ControlRigAssetPath.IsNull();
				if (Error.IsEmpty() && !bSuccessful)
				{
					Error = LOCTEXT("ExplicitRigRequired", "Select a Control Rig asset, or choose Auto or FK.");
				}
				return;
			}
			if (Tier == ETier::Skeleton)
			{
				bComplete = true;
				bSuccessful = true;
				Error = FText::GetEmpty();
				return;
			}
			Tier = static_cast<ETier>(static_cast<int32>(Tier) + 1);
			CandidateIndex = 0;
		}

		void Tick()
		{
			if (bComplete)
			{
				return;
			}
			if (!Settings.bSetupLayeredControlRig || Settings.RigSelection == EAnimGenOfflineRigSelection::FK)
			{
				bComplete = true;
				bSuccessful = true;
				return;
			}
			if (PendingHandle && !PendingHandle->HasLoadCompleted() && !PendingHandle->WasCanceled())
			{
				return;
			}
			PendingHandle.Reset();
			AActor* CharacterActor = Actor.Get();
			if (bRequiresActor && !IsValid(CharacterActor))
			{
				bComplete = true;
				Error = LOCTEXT("RigActorUnavailable", "The character is no longer available. Select a character source again.");
				return;
			}
			if (!PendingLoadPath.IsNull())
			{
				const FSoftObjectPath LoadPath = PendingLoadPath;
				PendingLoadPath.Reset();
				if (RequestAsset(LoadPath))
				{
					return;
				}
			}
			if (!Mesh)
			{
				IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
				if (Registry.IsLoadingAssets())
				{
					return;
				}
				const USkeletalMeshComponent* Component = CharacterActor ? Settings.MainMesh.ResolveComponent(*CharacterActor) : nullptr;
				USkeletalMesh* TargetMesh = Component ? Component->GetSkeletalMeshAsset() : Cast<USkeletalMesh>(Settings.SkeletalMeshPath.ResolveObject());
				if (!TargetMesh)
				{
					if (!bRequestedMesh && !CharacterActor)
					{
						bRequestedMesh = true;
						if (!Settings.SkeletalMeshPath.IsNull())
						{
							PendingLoadPath = Settings.SkeletalMeshPath;
							return;
						}
					}
					bComplete = true;
					Error = LOCTEXT("RigNeedsMesh", "Select a valid Main Mesh before choosing a Control Rig.");
					return;
				}
				Mesh.Reset(TargetMesh);
			}
			USkeletalMesh* TargetMesh = Mesh.Get();
			if (!TargetMesh || TargetMesh->IsCompiling())
			{
				return;
			}
			if (!bDiscovered)
			{
				DiscoverCandidates();
				return;
			}
			while (!bComplete && CandidateIndex >= TierCandidates[static_cast<int32>(Tier)].Num())
			{
				if (Tier == ETier::ExactMesh && !bMetadataDiscovered)
				{
					DiscoverMetadataCandidates();
					return;
				}
				FinishTier();
			}
			if (bComplete)
			{
				return;
			}
			const TArray<FSoftObjectPath>& Candidates = TierCandidates[static_cast<int32>(Tier)];
			if (PreloadedTier != Tier)
			{
				PreloadedTier = Tier;
				TierLoadPaths.Reset();
				TierLoadIndex = 0;
				GatherControlRigLoadOrder(Candidates, TierLoadPaths);
				LoadedAssets.Reserve(LoadedAssets.Num() + TierLoadPaths.Num());
			}
			while (TierLoadIndex < TierLoadPaths.Num())
			{
				const FSoftObjectPath& LoadPath = TierLoadPaths[TierLoadIndex++];
				if (UObject* LoadedAsset = LoadPath.ResolveObject())
				{
					LoadedAssets.Emplace(LoadedAsset);
				}
				else if (!RequestedPaths.Contains(LoadPath))
				{
					PendingLoadPath = LoadPath;
					return;
				}
			}
			const FSoftObjectPath& Candidate = Candidates[CandidateIndex];
			UObject* CandidateAsset = Candidate.ResolveObject();
			if (!CandidateAsset)
			{
				const int32 RequestIndex = RequestedPaths.IndexOfByKey(Candidate);
				const TSharedPtr<FStreamableHandle> Handle = Handles.IsValidIndex(RequestIndex) ? Handles[RequestIndex] : nullptr;
				if (Handle && !Handle->HasLoadCompleted() && !Handle->WasCanceled())
				{
					return;
				}
				if (Tier == ETier::Explicit)
				{
					Error = LOCTEXT("InvalidRig", "The selected Control Rig could not be loaded.");
				}
				++CandidateIndex;
				return;
			}
			if (!CompatibilityValidator)
			{
				LoadedAssets.Emplace(CandidateAsset);
				CandidateValidationStartTime = FPlatformTime::Seconds();
				CompatibilityValidator = MakeShared<FAnimGenOfflineControlRigCompatibilityValidator>(*CandidateAsset, *TargetMesh, bRunAsync);
			}
			CompatibilityValidator->Tick();
			if (!CompatibilityValidator->IsComplete())
			{
				return;
			}
			if (Tier == ETier::Explicit)
			{
				ExplicitValidator = CompatibilityValidator;
			}
			UE_LOGF(LogAnimGenOffline, Verbose, "Control Rig validation '%ls' completed in %.3f seconds",
				*Candidate.ToString(), FPlatformTime::Seconds() - CandidateValidationStartTime);
			if (CompatibilityValidator->IsSuccessful())
			{
				ValidCandidates.Add(Candidate);
				CompletedValidators.Add(MoveTemp(CompatibilityValidator));
			}
			else if (CompatibilityValidator->IsMetadataUnavailable())
			{
				MetadataError = FText::Format(LOCTEXT("RigCandidateMetadataUnavailable", "Control Rig {0}: {1}"),
					FText::FromString(Candidate.ToString()), CompatibilityValidator->GetError());
			}
			else if (Tier == ETier::Explicit)
			{
				Error = CompatibilityValidator->GetError();
			}
			CompatibilityValidator.Reset();
			++CandidateIndex;
		}

		FAnimGenOfflineCharacterSettings Settings;
		TWeakObjectPtr<AActor> Actor;
		TStrongObjectPtr<USkeletalMesh> Mesh;
		TSharedPtr<FAnimGenOfflineControlRigCompatibilityValidator> CompatibilityValidator;
		TSharedPtr<FAnimGenOfflineControlRigCompatibilityValidator> ExplicitValidator;
		TArray<TSharedPtr<FAnimGenOfflineControlRigCompatibilityValidator>> CompletedValidators;
		TArray<TStrongObjectPtr<UObject>> LoadedAssets;
		TArray<TSharedPtr<FStreamableHandle>> Handles;
		TSharedPtr<FStreamableHandle> PendingHandle;
		TArray<FSoftObjectPath> TierCandidates[static_cast<int32>(ETier::Count)];
		TArray<FSoftObjectPath> TierLoadPaths;
		TArray<FSoftObjectPath> ValidCandidates;
		TArray<FSoftObjectPath> RequestedPaths;
		FSoftObjectPath ResolvedRig;
		FSoftObjectPath PendingLoadPath;
		FText Error;
		FText MetadataError;
		ETier Tier = ETier::Generator;
		ETier PreloadedTier = ETier::Count;
		int32 CandidateIndex = 0;
		int32 TierLoadIndex = 0;
		double CandidateValidationStartTime = 0.0;
		bool bRequiresActor = false;
		bool bRunAsync = false;
		bool bRequestedMesh = false;
		bool bDiscovered = false;
		bool bMetadataDiscovered = false;
		bool bComplete = false;
		bool bSuccessful = false;
	};

	FAnimGenOfflineCharacterRigResolver::FAnimGenOfflineCharacterRigResolver(const FAnimGenOfflineCharacterSettings& Settings, AActor* Actor, bool bRunAsync)
		: Implementation(MakeUnique<FImplementation>(Settings, Actor, bRunAsync))
	{
	}

	FAnimGenOfflineCharacterRigResolver::~FAnimGenOfflineCharacterRigResolver() = default;

	void FAnimGenOfflineCharacterRigResolver::Tick()
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_ResolveCharacterRig);
		check(IsInGameThread());
		Implementation->Tick();
	}

	void FAnimGenOfflineCharacterRigResolver::Cancel()
	{
		check(IsInGameThread());
		Implementation->Cancel();
	}

	bool FAnimGenOfflineCharacterRigResolver::IsComplete() const
	{
		return Implementation->bComplete;
	}

	bool FAnimGenOfflineCharacterRigResolver::IsSuccessful() const
	{
		return Implementation->bComplete && Implementation->bSuccessful;
	}

	const FSoftObjectPath& FAnimGenOfflineCharacterRigResolver::GetResolvedRig() const
	{
		return Implementation->ResolvedRig;
	}

	TSharedPtr<FAnimGenOfflineControlRigCompatibilityValidator> FAnimGenOfflineCharacterRigResolver::GetResolvedValidator() const
	{
		if (Implementation->bComplete && Implementation->ExplicitValidator)
		{
			return Implementation->ExplicitValidator;
		}
		return IsSuccessful() && Implementation->CompletedValidators.Num() == 1
			? Implementation->CompletedValidators[0] : nullptr;
	}

	void FAnimGenOfflineCharacterRigResolver::GetProgress(FText& OutStatus, TOptional<float>& OutProgress) const
	{
		OutProgress.Reset();
		if (Implementation->bComplete)
		{
			OutStatus = Implementation->bSuccessful
				? LOCTEXT("RigPreparationReady", "Control Rig preparation complete.") : Implementation->Error;
			return;
		}
		if (!Implementation->PendingLoadPath.IsNull() || Implementation->PendingHandle)
		{
			const FSoftObjectPath& LoadPath = !Implementation->PendingLoadPath.IsNull()
				? Implementation->PendingLoadPath : Implementation->RequestedPaths.Last();
			if (Implementation->TierLoadIndex > 0 && Implementation->TierLoadPaths.Num() > 1)
			{
				const float AssetProgress = Implementation->PendingHandle ? Implementation->PendingHandle->GetProgress() : 0.0f;
				OutProgress = (Implementation->TierLoadIndex - 1 + AssetProgress) / Implementation->TierLoadPaths.Num();
			}
			OutStatus = FText::Format(LOCTEXT("LoadingRigAssetProgress", "Loading Control Rig asset: {0}"),
				FText::FromString(LoadPath.GetAssetName()));
			return;
		}
		const USkeletalMesh* Mesh = Implementation->Mesh.Get();
		if (Mesh && Mesh->IsCompiling())
		{
			OutStatus = FText::Format(LOCTEXT("WaitingForRigMeshProgress", "Waiting for skeletal mesh compilation: {0}"),
				FText::FromString(Mesh->GetName()));
			return;
		}
		if (!Implementation->bDiscovered)
		{
			OutStatus = LOCTEXT("DiscoveringRigProgress", "Finding a compatible Control Rig...");
			return;
		}
		const TArray<FSoftObjectPath>& Candidates = Implementation->TierCandidates[static_cast<int32>(Implementation->Tier)];
		if (Candidates.IsValidIndex(Implementation->CandidateIndex) && Mesh)
		{
			OutStatus = FText::Format(LOCTEXT("ValidatingNamedRigProgress", "Checking Control Rig {0} against skeletal mesh {1}..."),
				FText::FromString(Candidates[Implementation->CandidateIndex].GetAssetName()), FText::FromString(Mesh->GetName()));
			return;
		}
		OutStatus = LOCTEXT("DiscoveringRigProgress", "Finding a compatible Control Rig...");
	}

	const FText& FAnimGenOfflineCharacterRigResolver::GetError() const
	{
		return Implementation->Error;
	}

	const TArray<FSoftObjectPath>& FAnimGenOfflineCharacterRigResolver::GetCandidates() const
	{
		return Implementation->ValidCandidates;
	}

	const TArray<FSoftObjectPath>& FAnimGenOfflineCharacterRigResolver::GetRequestedAssetPaths() const
	{
		return Implementation->RequestedPaths;
	}

}

#undef LOCTEXT_NAMESPACE
