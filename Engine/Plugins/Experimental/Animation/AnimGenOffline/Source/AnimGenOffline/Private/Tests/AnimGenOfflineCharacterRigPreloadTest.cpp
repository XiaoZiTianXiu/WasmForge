// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineCharacterRigSelection.h"

#include "AnimGenOfflineCharacterFavorite.h"
#include "AnimGenOfflineCharacterSource.h"
#include "GameFramework/Actor.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineCharacterFavoriteAsset.h"
#include "AnimGenOfflineCharacterFavoriteStore.h"
#include "AnimGenOfflineRegistry.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/AssetRegistryState.h"
#include "Rigs/RigHierarchyController.h"
#include "ReferenceSkeleton.h"
#include "Units/Execution/RigUnit_InverseExecution.h"
#include "ControlRigRuntimeAsset.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Modules/ModuleManager.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AnimGenOffline
{
	// 1. Gather disabled, FK, explicit, legacy, and Auto rig paths across exact mesh and skeleton metadata tiers.
	// 2. Verify path preservation and deduplication, then resolve unloaded inputs without retrying asset loads.
	// 3. Remove temporary registry fixtures and the asset load observer.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterRigPreloadTest,
		"Animation.AnimGenOffline.Core.Character.ControlRigPreload",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineCharacterRigPreloadTest::RunTest(const FString& Parameters)
	{
		const FString PackageName = TEXT("/Temp/CharacterRigPreload_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const TStrongObjectPtr<UPackage> PackageGuard(CreatePackage(*PackageName));
		UPackage* Package = PackageGuard.Get();
		if (!Package)
		{
			AddError(TEXT("Control Rig preload requires a fixture package."));
			return false;
		}
		const TStrongObjectPtr<USkeleton> SkeletonGuard(NewObject<USkeleton>(Package, "CharacterSkeleton"));
		const TStrongObjectPtr<USkeleton> UnrelatedSkeletonGuard(NewObject<USkeleton>(Package, "UnrelatedSkeleton"));
		USkeleton* Skeleton = SkeletonGuard.Get();
		USkeleton* UnrelatedSkeleton = UnrelatedSkeletonGuard.Get();
		if (!Skeleton || !UnrelatedSkeleton)
		{
			AddError(TEXT("Control Rig preload requires fixture skeletons."));
			return false;
		}

		TArray<TStrongObjectPtr<UObject>> Assets;
		Assets.Reserve(9);
		ON_SCOPE_EXIT
		{
			for (const TStrongObjectPtr<UObject>& AssetGuard : Assets)
			{
				UObject* Asset = AssetGuard.Get();
				if (Asset)
				{
					FAssetRegistryModule::AssetDeleted(Asset);
				}
			}
		};
		const auto RegisterAsset = [&Assets](UObject* Asset)
		{
			if (!Asset)
			{
				return;
			}
			Asset->SetFlags(RF_Public);
			Assets.Emplace(Asset);
			FAssetRegistryModule::AssetCreated(Asset);
		};
		USkeletalMesh* Mesh = NewObject<USkeletalMesh>(Package, "CharacterMesh");
		USkeletalMesh* SiblingMesh = NewObject<USkeletalMesh>(Package, "SiblingMesh");
		USkeletalMesh* UnrelatedMesh = NewObject<USkeletalMesh>(Package, "UnrelatedMesh");
		if (!Mesh || !SiblingMesh || !UnrelatedMesh)
		{
			AddError(TEXT("Control Rig preload requires fixture meshes."));
			return false;
		}
		Mesh->SetSkeleton(Skeleton);
		SiblingMesh->SetSkeleton(Skeleton);
		UnrelatedMesh->SetSkeleton(UnrelatedSkeleton);
		RegisterAsset(Mesh);
		RegisterAsset(SiblingMesh);
		RegisterAsset(UnrelatedMesh);

		UControlRigRuntimeAsset* ExactRig = NewObject<UControlRigRuntimeAsset>(Package, "ExactMeshRig");
		UControlRigRuntimeAsset* HierarchyMeshRig = NewObject<UControlRigRuntimeAsset>(Package, "HierarchyMeshRig");
		UControlRigRuntimeAsset* SkeletonRig = NewObject<UControlRigRuntimeAsset>(Package, "SkeletonFallbackRig");
		UControlRigRuntimeAsset* SiblingRig = NewObject<UControlRigRuntimeAsset>(Package, "PreviewSkeletonFallbackRig");
		UControlRigRuntimeAsset* UnrelatedRig = NewObject<UControlRigRuntimeAsset>(Package, "UnrelatedRig");
		UControlRigRuntimeAsset* UntaggedRig = NewObject<UControlRigRuntimeAsset>(Package, "UntaggedRig");
		if (!ExactRig || !HierarchyMeshRig || !SkeletonRig || !SiblingRig || !UnrelatedRig || !UntaggedRig)
		{
			AddError(TEXT("Control Rig preload requires fixture rigs."));
			return false;
		}
		ExactRig->SetPreviewSkeletalMesh(Mesh);
		HierarchyMeshRig->GetSourceHierarchyImport() = Mesh;
		SkeletonRig->GetSourceHierarchyImport() = Skeleton;
		SiblingRig->SetPreviewSkeletalMesh(SiblingMesh);
		UnrelatedRig->SetPreviewSkeletalMesh(UnrelatedMesh);
		RegisterAsset(ExactRig);
		RegisterAsset(HierarchyMeshRig);
		RegisterAsset(SkeletonRig);
		RegisterAsset(SiblingRig);
		RegisterAsset(UnrelatedRig);
		RegisterAsset(UntaggedRig);

		int32 NumAssetLoads = 0;
		const FDelegateHandle AssetLoadedHandle = FCoreUObjectDelegates::OnAssetLoaded.AddLambda([&NumAssetLoads](UObject* Asset)
		{
			++NumAssetLoads;
		});
		ON_SCOPE_EXIT
		{
			FCoreUObjectDelegates::OnAssetLoaded.Remove(AssetLoadedHandle);
		};
		const FSoftObjectPath ExistingPath(PackageName + TEXT(".ExistingLoad"));
		const FSoftObjectPath ExplicitPath(PackageName + TEXT(".ExplicitUnloadedRig"));
		FAnimGenOfflineCharacterSettings Settings;
		Settings.SkeletalMeshPath = FSoftObjectPath(Mesh);
		Settings.ControlRigAssetPath = ExplicitPath;
		Settings.PoseGeneratorClass.Reset();
		Settings.bSetupLayeredControlRig = false;
		Settings.RigSelection = EAnimGenOfflineRigSelection::Explicit;
		TArray<FSoftObjectPath> LoadPaths = {ExistingPath};
		GatherCharacterControlRigLoadPaths(Settings, nullptr, LoadPaths);
		TestEqual(TEXT("Disabled Control Rig setup preserves existing loads and adds nothing"), LoadPaths.Num(), 1);
		TestTrue(TEXT("Disabled setup does not replace the caller's source load"), LoadPaths.Contains(ExistingPath));

		Settings.bSetupLayeredControlRig = true;
		Settings.RigSelection = EAnimGenOfflineRigSelection::FK;
		GatherCharacterControlRigLoadPaths(Settings, nullptr, LoadPaths);
		TestEqual(TEXT("FK bone controls add no Control Rig loads"), LoadPaths.Num(), 1);

		Settings.RigSelection = EAnimGenOfflineRigSelection::Explicit;
		GatherCharacterControlRigLoadPaths(Settings, nullptr, LoadPaths);
		GatherCharacterControlRigLoadPaths(Settings, nullptr, LoadPaths);
		TestEqual(TEXT("Explicit selection appends only the chosen rig without duplicates"), LoadPaths.Num(), 2);
		TestTrue(TEXT("An unloaded explicit rig path is collected without resolving it"), LoadPaths.Contains(ExplicitPath));
		TestNull(TEXT("The explicit rig remains unloaded"), ExplicitPath.ResolveObject());
		LoadPaths.Reset();
		Settings.RigSelection = EAnimGenOfflineRigSelection::Legacy;
		GatherCharacterControlRigLoadPaths(Settings, nullptr, LoadPaths);
		TestEqual(TEXT("Legacy mesh defaults preload only their configured rig"), LoadPaths.Num(), 1);
		TestTrue(TEXT("Legacy selection preserves an unloaded default rig path"), LoadPaths.Contains(ExplicitPath));
		LoadPaths.Reset();
		Settings.RigSelection = EAnimGenOfflineRigSelection::Explicit;
		Settings.ControlRigAssetPath.Reset();
		GatherCharacterControlRigLoadPaths(Settings, nullptr, LoadPaths);
		TestTrue(TEXT("An empty explicit selection adds no loads"), LoadPaths.IsEmpty());

		Settings.RigSelection = EAnimGenOfflineRigSelection::Auto;
		LoadPaths.Add(ExistingPath);
		GatherCharacterControlRigLoadPaths(Settings, nullptr, LoadPaths);
		GatherCharacterControlRigLoadPaths(Settings, nullptr, LoadPaths);
		TestEqual(TEXT("Auto appends all matching priority tiers once"), LoadPaths.Num(), 5);
		TestTrue(TEXT("Auto preserves source loads gathered by the caller"), LoadPaths.Contains(ExistingPath));
		TestTrue(TEXT("Auto includes the exact preview mesh candidate"), LoadPaths.Contains(FSoftObjectPath(ExactRig)));
		TestTrue(TEXT("Auto includes exact source hierarchy mesh candidates"), LoadPaths.Contains(FSoftObjectPath(HierarchyMeshRig)));
		TestTrue(TEXT("Auto retains skeleton candidates if an exact candidate fails validation"), LoadPaths.Contains(FSoftObjectPath(SkeletonRig)));
		TestTrue(TEXT("Auto derives fallback skeleton matches from preview mesh registry tags"), LoadPaths.Contains(FSoftObjectPath(SiblingRig)));
		TestFalse(TEXT("Auto excludes a rig with an unrelated skeleton"), LoadPaths.Contains(FSoftObjectPath(UnrelatedRig)));
		TestFalse(TEXT("Auto excludes rigs without matching metadata"), LoadPaths.Contains(FSoftObjectPath(UntaggedRig)));
		TestEqual(TEXT("Gathering preload paths never loads full assets"), NumAssetLoads, 0);
		FSoftObjectPath ResolvedRig;
		FText ResolutionError;
		Settings.RigSelection = EAnimGenOfflineRigSelection::Explicit;
		Settings.ControlRigAssetPath = ExplicitPath;
		TestFalse(TEXT("Preload only resolution reports an unloaded explicit rig without retrying"),
			ResolveCharacterControlRig(Settings, nullptr, ResolvedRig, ResolutionError, nullptr, false));
		TestFalse(TEXT("The unavailable explicit rig has a repairable error"), ResolutionError.IsEmpty());
		Settings.RigSelection = EAnimGenOfflineRigSelection::FK;
		TestTrue(TEXT("Preload only FK succeeds without loading assets"),
			ResolveCharacterControlRig(Settings, nullptr, ResolvedRig, ResolutionError, nullptr, false));
		TestTrue(TEXT("Preload only FK leaves the rig empty"), ResolvedRig.IsNull());
		Settings.RigSelection = EAnimGenOfflineRigSelection::Auto;
		Settings.SkeletalMeshPath = FSoftObjectPath(PackageName + TEXT(".MissingMesh"));
		TestFalse(TEXT("Preload only resolution does not retry loading a missing target mesh"),
			ResolveCharacterControlRig(Settings, nullptr, ResolvedRig, ResolutionError, nullptr, false));
		TestFalse(TEXT("A missing preloaded mesh has a repairable error"), ResolutionError.IsEmpty());
		TestEqual(TEXT("Preload only rig resolution never loads full assets"), NumAssetLoads, 0);
		return true;
	}
	// 1. Discover an already loaded legacy favorite together with a missing favorite using preload only discovery, twice like a store refresh.
	// 2. Verify the missing favorite is reported once and not again on the refresh.
	// 3. Verify the store remains available, preserves the loaded favorite ID, and skips unresolved assets without loading them.
	// 4. Remove the asset load observer when the scoped fixture leaves scope.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineFavoritePreloadOnlyTest,
		"Animation.AnimGenOffline.Core.Character.Favorites.PreloadOnly",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineFavoritePreloadOnlyTest::RunTest(const FString& Parameters)
	{
		const TStrongObjectPtr<UPackage> PackageGuard(CreatePackage(*(TEXT("/Temp/FavoritePreloadOnly_") + FGuid::NewGuid().ToString(EGuidFormats::Digits))));
		UPackage* Package = PackageGuard.Get();
		if (!Package)
		{
			AddError(TEXT("Favorite preload requires a fixture package."));
			return false;
		}
		const TStrongObjectPtr<UAnimGenOfflineCharacterFavoriteAsset> AssetGuard(NewObject<UAnimGenOfflineCharacterFavoriteAsset>(Package, "LoadedFavorite", RF_Public));
		UAnimGenOfflineCharacterFavoriteAsset* Asset = AssetGuard.Get();
		if (!Asset)
		{
			AddError(TEXT("Favorite preload requires a fixture favorite."));
			return false;
		}
		Asset->Favorite.FavoriteId = "Preloaded.Character";
		Asset->Favorite.Name = TEXT("Preloaded Character");
		Asset->Favorite.Settings.PoseGeneratorClass = FSoftClassPath(TEXT("/Script/PreloadFixture.PoseGenerator"));
		const FAssetData LoadedData(Asset, FAssetData::ECreationFlags::SkipAssetRegistryTagsGathering);
		const FString MissingPackageName = Package->GetName() + TEXT("_Missing");
		const FAssetData MissingData(MissingPackageName, MissingPackageName + TEXT(".MissingFavorite"),
			UAnimGenOfflineCharacterFavoriteAsset::StaticClass()->GetClassPathName());
		TArray<FAssetData> AssetDataList = {LoadedData, MissingData};
		FAnimGenOfflineRegistry Registry;
		FAnimGenOfflineCharacterFavoriteStore Store(Registry);
		int32 NumAssetLoads = 0;
		const FDelegateHandle AssetLoadedHandle = FCoreUObjectDelegates::OnAssetLoaded.AddLambda([&NumAssetLoads](UObject* LoadedAsset)
		{
			++NumAssetLoads;
		});
		ON_SCOPE_EXIT
		{
			FCoreUObjectDelegates::OnAssetLoaded.Remove(AssetLoadedHandle);
		};
		AddExpectedMessagePlain(TEXT("Skipping character favorite asset"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		Store.LoadAssets(AssetDataList, false);
		Store.LoadAssets(AssetDataList, false);
		TestTrue(TEXT("Preload only discovery leaves the store available for repair"), Store.IsLoaded());
		TestEqual(TEXT("Preload only discovery keeps loaded legacy favorites and skips missing ones"), Store.GetFavorites().Num(), 1);
		if (Store.GetFavorites().Num() == 1)
		{
			TestEqual(TEXT("The loaded legacy favorite keeps its stable ID"), Store.GetFavorites()[0].Favorite.FavoriteId, Asset->Favorite.FavoriteId);
		}
		TestEqual(TEXT("Preload only discovery never loads full favorite assets"), NumAssetLoads, 0);
		TestNull(TEXT("The skipped favorite remains unresolved"), MissingData.GetSoftObjectPath().ResolveObject());
		return true;
	}
	// 1. Discover loaded and unavailable exact rig candidates, then resolve using only preloaded assets.
	// 2. Verify the valid rig succeeds without ambiguity, retry loads, or resolving the unavailable candidate.
	// 3. Remove temporary registry fixtures and the asset load observer.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflinePartialRigPreloadTest,
		"Animation.AnimGenOffline.Core.Character.ControlRigPartialPreload",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflinePartialRigPreloadTest::RunTest(const FString& Parameters)
	{
		const FString PackageName = TEXT("/Temp/AnimGenOfflineTests/PartialRigPreload_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const TStrongObjectPtr<UPackage> PackageGuard(CreatePackage(*PackageName));
		UPackage* Package = PackageGuard.Get();
		if (!Package)
		{
			AddError(TEXT("Partial rig preload requires a fixture package."));
			return false;
		}
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		ON_SCOPE_EXIT
		{
			Registry.PackageDeleted(Package);
		};
		const TStrongObjectPtr<USkeleton> SkeletonGuard(NewObject<USkeleton>(Package, "CharacterSkeleton"));
		const TStrongObjectPtr<USkeletalMesh> MeshGuard(NewObject<USkeletalMesh>(Package, "CharacterMesh", RF_Public));
		const TStrongObjectPtr<UControlRigRuntimeAsset> RigGuard(NewObject<UControlRigRuntimeAsset>(Package, "LoadedRig", RF_Public));
		USkeleton* Skeleton = SkeletonGuard.Get();
		USkeletalMesh* Mesh = MeshGuard.Get();
		UControlRigRuntimeAsset* Rig = RigGuard.Get();
		if (!Skeleton || !Mesh || !Rig)
		{
			AddError(TEXT("Partial rig preload requires skeleton, mesh, and rig fixtures."));
			return false;
		}
		Mesh->SetSkeleton(Skeleton);
		{
			FReferenceSkeletonModifier Modifier(Mesh->GetRefSkeleton(), Skeleton);
			Modifier.Add(FMeshBoneInfo("RootJoint", TEXT("RootJoint"), INDEX_NONE), FTransform::Identity);
		}
		URigHierarchy* Hierarchy = Rig->GetHierarchy();
		if (!Hierarchy)
		{
			Hierarchy = NewObject<URigHierarchy>(Rig);
			Rig->SetHierarchy(Hierarchy);
		}
		URigHierarchyController* Controller = Hierarchy ? Hierarchy->GetController(true) : nullptr;
		if (!Hierarchy || !Controller)
		{
			AddError(TEXT("Partial rig preload requires a hierarchy controller."));
			return false;
		}
		Controller->AddBone("RootJoint", {}, FTransform::Identity, true, ERigBoneType::Imported);
		Rig->GetSupportedEventNames().Add(FRigUnit_InverseExecution::EventName);
		Rig->SetPreviewSkeletalMesh(Mesh);
		Rig->GetSourceHierarchyImport() = Mesh;
		Registry.AssetCreated(Mesh);
		Registry.AssetCreated(Rig);
		FText ValidationError;
		if (!TestTrue(TEXT("The loaded candidate passes rig preflight"), FAnimGenOfflineControlRigAuthoring::ValidateRigForMesh(FSoftObjectPath(Rig), *Mesh, ValidationError)))
		{
			AddError(ValidationError.ToString());
			return false;
		}
		const FString MissingPackageName = PackageName + TEXT("_Missing");
		const TStrongObjectPtr<UPackage> MissingPackageGuard(CreatePackage(*MissingPackageName));
		UPackage* MissingPackage = MissingPackageGuard.Get();
		if (!MissingPackage)
		{
			AddError(TEXT("Partial rig preload requires a separate metadata package."));
			return false;
		}
		ON_SCOPE_EXIT
		{
			Registry.PackageDeleted(MissingPackage);
		};
		const FSoftObjectPath MissingRigPath(MissingPackageName + TEXT(".MissingRig"));
		FAssetDataTagMap Tags;
		Tags.Add("PreviewSkeletalMesh", Mesh->GetPathName());
		FAssetRegistryState MissingState;
		MissingState.AddAssetData(new FAssetData(MissingPackageName, MissingRigPath.ToString(),
			UControlRigRuntimeAsset::StaticClass()->GetClassPathName(), MoveTemp(Tags)));
		Registry.AppendState(MissingState);
		FAnimGenOfflineCharacterSettings Settings;
		Settings.SkeletalMeshPath = FSoftObjectPath(Mesh);
		Settings.RigSelection = EAnimGenOfflineRigSelection::Auto;
		Settings.bSetupLayeredControlRig = true;
		TArray<FSoftObjectPath> LoadPaths;
		GatherCharacterControlRigLoadPaths(Settings, nullptr, LoadPaths);
		TestTrue(TEXT("Discovery includes the loaded exact rig candidate"), LoadPaths.Contains(FSoftObjectPath(Rig)));
		TestTrue(TEXT("Discovery includes the unavailable exact rig candidate"), LoadPaths.Contains(MissingRigPath));
		int32 NumAssetLoads = 0;
		const FDelegateHandle AssetLoadedHandle = FCoreUObjectDelegates::OnAssetLoaded.AddLambda([&NumAssetLoads](UObject* LoadedAsset)
		{
			++NumAssetLoads;
		});
		ON_SCOPE_EXIT
		{
			FCoreUObjectDelegates::OnAssetLoaded.Remove(AssetLoadedHandle);
		};
		FSoftObjectPath ResolvedRig;
		FText Error;
		TArray<FSoftObjectPath> Candidates;
		TestTrue(TEXT("Partial preload resolves a valid rig despite an unavailable matching candidate"),
			ResolveCharacterControlRig(Settings, nullptr, ResolvedRig, Error, &Candidates, false));
		TestEqual(TEXT("Partial preload retains the valid exact rig"), ResolvedRig, FSoftObjectPath(Rig));
		TestEqual(TEXT("Unavailable candidates do not introduce ambiguity"), Candidates.Num(), 1);
		TestEqual(TEXT("Partial preload resolution never retries unavailable asset loads"), NumAssetLoads, 0);
		TestNull(TEXT("The unavailable exact rig remains unloaded"), MissingRigPath.ResolveObject());
		return true;
	}
	// 1. Resolve exact rig candidates incrementally, cancel another resolver, then introduce an ambiguous exact candidate.
	// 2. Verify tier priority, per tick candidate progress, cancellation, and reuse of completed validation.
	// 3. Change the hierarchy and verify the retained validator invalidates its successful result.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineIncrementalRigResolverTest,
		"Animation.AnimGenOffline.Core.Character.IncrementalControlRigResolver",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineIncrementalRigResolverTest::RunTest(const FString& Parameters)
	{
		const FString PackageName = TEXT("/Temp/AnimGenOfflineTests/IncrementalRig_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const TStrongObjectPtr<UPackage> PackageGuard(CreatePackage(*PackageName));
		const TStrongObjectPtr<UPackage> FallbackPackageGuard(CreatePackage(*(PackageName + TEXT("_Fallback"))));
		UPackage* Package = PackageGuard.Get();
		UPackage* FallbackPackage = FallbackPackageGuard.Get();
		if (!Package || !FallbackPackage)
		{
			AddError(TEXT("Incremental rig resolution requires fixture packages."));
			return false;
		}
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		ON_SCOPE_EXIT
		{
			Registry.PackageDeleted(Package);
			Registry.PackageDeleted(FallbackPackage);
		};
		const TStrongObjectPtr<USkeleton> SkeletonGuard(NewObject<USkeleton>(Package, "Skeleton"));
		const TStrongObjectPtr<USkeletalMesh> MeshGuard(NewObject<USkeletalMesh>(Package, "Mesh", RF_Public));
		const TStrongObjectPtr<UControlRigRuntimeAsset> RigGuard(NewObject<UControlRigRuntimeAsset>(Package, "ExactRig", RF_Public));
		USkeleton* Skeleton = SkeletonGuard.Get();
		USkeletalMesh* Mesh = MeshGuard.Get();
		UControlRigRuntimeAsset* Rig = RigGuard.Get();
		if (!Skeleton || !Mesh || !Rig)
		{
			AddError(TEXT("Incremental rig resolution requires skeleton, mesh, and rig fixtures."));
			return false;
		}
		Mesh->SetSkeleton(Skeleton);
		{
			FReferenceSkeletonModifier Modifier(Mesh->GetRefSkeleton(), Skeleton);
			Modifier.Add(FMeshBoneInfo("RootJoint", TEXT("RootJoint"), INDEX_NONE), FTransform::Identity);
		}
		URigHierarchy* Hierarchy = Rig->GetHierarchy();
		if (!Hierarchy)
		{
			Hierarchy = NewObject<URigHierarchy>(Rig);
			Rig->SetHierarchy(Hierarchy);
		}
		URigHierarchyController* Controller = Hierarchy ? Hierarchy->GetController(true) : nullptr;
		if (!Hierarchy || !Controller)
		{
			AddError(TEXT("Incremental rig resolution requires a hierarchy controller."));
			return false;
		}
		Controller->AddBone("RootJoint", {}, FTransform::Identity, true, ERigBoneType::Imported);
		Rig->GetSupportedEventNames().Add(FRigUnit_InverseExecution::EventName);
		Rig->SetPreviewSkeletalMesh(Mesh);
		Registry.AssetCreated(Mesh);
		Registry.AssetCreated(Rig);

		const FSoftObjectPath MissingFallbackPath(FallbackPackage->GetName() + TEXT(".UnloadedSkeletonRig"));
		FAssetDataTagMap Tags;
		Tags.Add("SourceHierarchyImport", Skeleton->GetPathName());
		FAssetRegistryState FallbackState;
		FallbackState.AddAssetData(new FAssetData(FallbackPackage->GetName(), MissingFallbackPath.ToString(),
			UControlRigRuntimeAsset::StaticClass()->GetClassPathName(), MoveTemp(Tags)));
		Registry.AppendState(FallbackState);
		FAnimGenOfflineCharacterSettings Settings;
		Settings.SkeletalMeshPath = FSoftObjectPath(Mesh);
		Settings.RigSelection = EAnimGenOfflineRigSelection::Auto;
		Settings.bSetupLayeredControlRig = true;
		TArray<FSoftObjectPath> DiscoveredPaths;
		GatherCharacterControlRigLoadPaths(Settings, nullptr, DiscoveredPaths);
		if (!TestTrue(TEXT("The skeleton fallback is a real registry candidate"), DiscoveredPaths.Contains(MissingFallbackPath)))
		{
			return false;
		}
		FAnimGenOfflineCharacterRigResolver ExactResolver(Settings, nullptr);
		ExactResolver.Tick();
		TestFalse(TEXT("Candidate discovery yields before validation"), ExactResolver.IsComplete());
		for (int32 TickIndex = 0; TickIndex < 3 && !ExactResolver.IsComplete(); ++TickIndex)
		{
			ExactResolver.Tick();
		}
		TestTrue(TEXT("Exact metadata resolution completes with a valid rig"), ExactResolver.IsSuccessful());
		TestEqual(TEXT("Exact metadata resolution selects the compatible rig"), ExactResolver.GetResolvedRig(), FSoftObjectPath(Rig));
		const TSharedPtr<FAnimGenOfflineControlRigCompatibilityValidator> SharedValidator = ExactResolver.GetResolvedValidator();
		if (!SharedValidator)
		{
			AddError(TEXT("Successful resolution must expose its completed compatibility validator."));
			return false;
		}
		TestTrue(TEXT("Resolved validation matches the selected inputs"), SharedValidator->MatchesInputs(*Rig, *Mesh));
		SharedValidator->Tick();
		TestTrue(TEXT("Reusing resolved validation retains its completed result"), SharedValidator->IsSuccessful());
		TestFalse(TEXT("Exact success never requests the unloaded skeleton fallback"), ExactResolver.GetRequestedAssetPaths().Contains(MissingFallbackPath));
		TestNull(TEXT("The skeleton fallback remains unloaded"), MissingFallbackPath.ResolveObject());

		FAnimGenOfflineCharacterRigResolver CanceledResolver(Settings, nullptr);
		CanceledResolver.Tick();
		CanceledResolver.Cancel();
		CanceledResolver.Tick();
		TestTrue(TEXT("Canceled resolution remains complete"), CanceledResolver.IsComplete());
		TestFalse(TEXT("Canceled resolution cannot produce a successful result"), CanceledResolver.IsSuccessful());
		TestTrue(TEXT("Cancellation before validation requests no assets"), CanceledResolver.GetRequestedAssetPaths().IsEmpty());

		const TStrongObjectPtr<UControlRigRuntimeAsset> SecondRigGuard(NewObject<UControlRigRuntimeAsset>(Package, "SecondExactRig", RF_Public));
		UControlRigRuntimeAsset* SecondRig = SecondRigGuard.Get();
		if (!SecondRig)
		{
			AddError(TEXT("Rig ambiguity requires a second fixture."));
			return false;
		}
		SecondRig->SetHierarchy(DuplicateObject<URigHierarchy>(Hierarchy, SecondRig));
		SecondRig->GetSupportedEventNames().Add(FRigUnit_InverseExecution::EventName);
		SecondRig->SetPreviewSkeletalMesh(Mesh);
		Registry.AssetCreated(SecondRig);
		FAnimGenOfflineCharacterRigResolver AmbiguousResolver(Settings, nullptr);
		int32 PreviousCandidateCount = 0;
		for (int32 TickIndex = 0; TickIndex < 12 && !AmbiguousResolver.IsComplete(); ++TickIndex)
		{
			AmbiguousResolver.Tick();
			const int32 CandidateCount = AmbiguousResolver.GetCandidates().Num();
			TestTrue(TEXT("Each tick validates at most one compatible candidate"), CandidateCount - PreviousCandidateCount <= 1);
			PreviousCandidateCount = CandidateCount;
		}
		TestTrue(TEXT("Ambiguous exact resolution completes"), AmbiguousResolver.IsComplete());
		TestFalse(TEXT("Multiple exact rigs require an explicit choice"), AmbiguousResolver.IsSuccessful());
		TestEqual(TEXT("Ambiguity exposes both compatible exact rigs"), AmbiguousResolver.GetCandidates().Num(), 2);
		TestFalse(TEXT("Ambiguity does not request the lower priority skeleton fallback"), AmbiguousResolver.GetRequestedAssetPaths().Contains(MissingFallbackPath));
		ExactResolver.Cancel();
		SharedValidator->Tick();
		TestTrue(TEXT("The checklist can retain validation after resolver cancellation"), SharedValidator->IsSuccessful());
		Controller->AddBone("ChangedRigBone", {}, FTransform::Identity, true, ERigBoneType::Imported);
		SharedValidator->Tick();
		TestTrue(TEXT("Reused validation still detects hierarchy changes"), SharedValidator->IsInvalidated());
		TestFalse(TEXT("A reused result cannot remain green after hierarchy changes"), SharedValidator->IsSuccessful());
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineControlRigModuleLoadOrderTest,
		"Animation.AnimGenOffline.Core.Character.ControlRigModuleLoadOrder",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineControlRigModuleLoadOrderTest::RunTest(const FString& Parameters)
	{
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		const FString Prefix = TEXT("/Temp/ControlRigModuleLoadOrder_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		TArray<TStrongObjectPtr<UPackage>> Packages;
		Packages.Reserve(6);
		ON_SCOPE_EXIT
		{
			for (const TStrongObjectPtr<UPackage>& Package : Packages)
			{
				if (UPackage* FixturePackage = Package.Get())
				{
					Registry.PackageDeleted(FixturePackage);
				}
			}
		};
		const auto RegisterMetadata = [&Registry, &Packages, &Prefix](const FString& Name, const FString& Modules)
		{
			const FString PackageName = Prefix + TEXT("/") + Name;
			Packages.Emplace(CreatePackage(*PackageName));
			FAssetDataTagMap Tags;
			Tags.Add("ModuleReferenceData", Modules);
			const FSoftObjectPath AssetPath(PackageName + TEXT(".") + Name);
			FAssetRegistryState State;
			State.AddAssetData(new FAssetData(PackageName, AssetPath.ToString(),
				UControlRigRuntimeAsset::StaticClass()->GetClassPathName(), MoveTemp(Tags)));
			Registry.AppendState(State);
			return AssetPath;
		};
		const FSoftObjectPath Leaf = RegisterMetadata(TEXT("Leaf"), TEXT("()"));
		const FSoftObjectPath Child = RegisterMetadata(TEXT("Child"), FString::Printf(
			TEXT("((ModulePath=\"Root\",ReferencedModuleAsset=(ControlRigAsset=\"%s\")))"), *Leaf.ToString()));
		const FSoftObjectPath Root = RegisterMetadata(TEXT("Root"), FString::Printf(
			TEXT("((ModulePath=\"Child\",ReferencedModuleAsset=(BlueprintRigClass=\"%s_C\")),(ModulePath=\"Shared\",ReferencedModuleAsset=(ControlRigAsset=\"%s\")))"),
			*Child.ToString(), *Leaf.ToString()));
		const FSoftObjectPath Legacy = RegisterMetadata(TEXT("Legacy"), FString::Printf(
			TEXT("((ModulePath=\"Root\",ReferencedModule=\"%s_C\"))"), *Child.ToString()));
		int32 NumLoadedAssets = 0;
		const FDelegateHandle LoadedHandle = FCoreUObjectDelegates::OnAssetLoaded.AddLambda([&NumLoadedAssets](UObject* Asset)
		{
			++NumLoadedAssets;
		});
		ON_SCOPE_EXIT
		{
			FCoreUObjectDelegates::OnAssetLoaded.Remove(LoadedHandle);
		};
		TArray<FSoftObjectPath> LoadOrder;
		GatherControlRigLoadOrder({Root, Root, Legacy, FSoftObjectPath()}, LoadOrder);
		const TArray<FSoftObjectPath> ExpectedOrder = {Leaf, Child, Root, Legacy};
		TestTrue(TEXT("Nested modules load before their owners, with shared dependencies deduplicated"), LoadOrder == ExpectedOrder);
		GatherControlRigLoadOrder({Root, Legacy}, LoadOrder);
		TestTrue(TEXT("Appending the same candidates preserves the existing load order"), LoadOrder == ExpectedOrder);
		TArray<FSoftObjectPath> LegacyOrder;
		GatherControlRigLoadOrder({Legacy}, LegacyOrder);
		TestTrue(TEXT("Legacy generated class references retain their nested module dependencies"),
			LegacyOrder == TArray<FSoftObjectPath>({Leaf, Child, Legacy}));
		const FSoftObjectPath CycleFirstPath(Prefix + TEXT("/CycleFirst.CycleFirst"));
		const FSoftObjectPath CycleSecondPath(Prefix + TEXT("/CycleSecond.CycleSecond"));
		RegisterMetadata(TEXT("CycleFirst"), FString::Printf(
			TEXT("((ReferencedModuleAsset=(ControlRigAsset=\"%s\")))"), *CycleSecondPath.ToString()));
		RegisterMetadata(TEXT("CycleSecond"), FString::Printf(
			TEXT("((ReferencedModuleAsset=(ControlRigAsset=\"%s\")))"), *CycleFirstPath.ToString()));
		TArray<FSoftObjectPath> CycleOrder;
		GatherControlRigLoadOrder({CycleFirstPath}, CycleOrder);
		TestTrue(TEXT("Cyclic metadata terminates without duplicating requests"),
			CycleOrder == TArray<FSoftObjectPath>({CycleSecondPath, CycleFirstPath}));
		TestEqual(TEXT("Dependency discovery never loads assets"), NumLoadedAssets, 0);
		TestNull(TEXT("The owning rig remains unloaded during metadata discovery"), Root.ResolveObject());
		return true;
	}

}

#endif
