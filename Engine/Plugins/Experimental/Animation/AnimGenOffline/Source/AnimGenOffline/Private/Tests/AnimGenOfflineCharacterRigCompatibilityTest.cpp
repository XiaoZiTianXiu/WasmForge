// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineControlRigAuthoring.h"

#include "AnimGenOfflineCharacterFavorite.h"
#include "AnimGenOfflineCharacterFavoriteStore.h"
#include "SAnimGenOfflineAddCharacterDialog.h"
#include "AnimGenOfflineCharacterRigSelection.h"
#include "AnimGenOfflineControlRigPoseImport.h"
#include "AnimGenOfflineRetargeting.h"
#include "AnimGenOfflineModule.h"
#include "Tests/AnimGenOfflineRegressionFixtures.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/RetargetOps/FKChainsOp.h"
#include "RetargetEditor/IKRetargeterController.h"
#include "Rig/IKRigDefinition.h"
#include "RigEditor/IKRigController.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "ControlRig.h"
#include "ControlRigRuntimeAsset.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/SkeletalMeshActor.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformProcess.h"
#include "Components/ChildActorComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "PreviewScene.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "ReferenceSkeleton.h"
#include "SkinnedAssetCompiler.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyController.h"
#include "Units/Execution/RigUnit_BeginExecution.h"
#include "Units/Execution/RigUnit_InverseExecution.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AnimGenOffline
{
	namespace
	{
		struct FCompatibilityFixture
		{
			FCompatibilityFixture()
				: Package(CreatePackage(*(TEXT("/Temp/AnimGenOfflineTests/RigCompatibility_") + FGuid::NewGuid().ToString(EGuidFormats::Digits)))),
				Skeleton(NewObject<USkeleton>(Package.Get(), "Skeleton")),
				Mesh(NewObject<USkeletalMesh>(Package.Get(), "Mesh", RF_Public)),
				Rig(NewObject<UControlRigRuntimeAsset>(Package.Get(), "Rig", RF_Public))
			{
			}

			bool Initialize(int32 NumBones, bool bImportOnlyLastBone = false)
			{
				USkeletalMesh* TargetMesh = Mesh.Get();
				USkeleton* TargetSkeleton = Skeleton.Get();
				UControlRigRuntimeAsset* TargetRig = Rig.Get();
				if (!TargetMesh || !TargetSkeleton || !TargetRig)
				{
					return false;
				}
				TargetMesh->SetSkeleton(TargetSkeleton);
				URigHierarchy* Hierarchy = TargetRig->GetHierarchy();
				if (!Hierarchy)
				{
					Hierarchy = NewObject<URigHierarchy>(TargetRig);
					TargetRig->SetHierarchy(Hierarchy);
				}
				URigHierarchyController* Controller = Hierarchy ? Hierarchy->GetController(true) : nullptr;
				if (!Hierarchy || !Controller)
				{
					return false;
				}
				FReferenceSkeletonModifier Modifier(TargetMesh->GetRefSkeleton(), TargetSkeleton);
				FRigElementKey Parent;
				for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
				{
					const FString BoneName = FString::Printf(TEXT("Joint%d"), BoneIndex);
					const FName Name(*BoneName);
					Modifier.Add(FMeshBoneInfo(Name, BoneName, BoneIndex - 1), FTransform::Identity);
					const ERigBoneType Type = !bImportOnlyLastBone || BoneIndex == NumBones - 1 ? ERigBoneType::Imported : ERigBoneType::User;
					Parent = Controller->AddBone(Name, Parent, FTransform::Identity, true, Type);
				}
				TargetRig->GetSupportedEventNames().Add(FRigUnit_InverseExecution::EventName);
				TargetRig->SetPreviewSkeletalMesh(TargetMesh);
				return true;
			}

			TStrongObjectPtr<UPackage> Package;
			TStrongObjectPtr<USkeleton> Skeleton;
			TStrongObjectPtr<USkeletalMesh> Mesh;
			TStrongObjectPtr<UControlRigRuntimeAsset> Rig;
		};

		void FinishCompatibility(FAnimGenOfflineControlRigCompatibilityValidator& Validator)
		{
			for (int32 TickIndex = 0; TickIndex < 256 && !Validator.IsComplete(); ++TickIndex)
			{
				Validator.Tick(8);
			}
		}

		int32 CountControlRigObjects()
		{
			int32 NumRigs = 0;
			for (TObjectIterator<UControlRig> RigIterator; RigIterator; ++RigIterator)
			{
				++NumRigs;
			}
			return NumRigs;
		}
	}

	// 1. Validate a deep imported hierarchy with bounded operations, then vary user ancestors and cancel pending work.
	// 2. Verify compatibility without asset loads or rig instances and invalidation after hierarchy, mesh, rig, or skeleton changes.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineIncrementalRigCompatibilityTest,
		"Animation.AnimGenOffline.Core.Character.IncrementalRigCompatibility.BudgetAndInvalidation",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineIncrementalRigCompatibilityTest::RunTest(const FString& Parameters)
	{
		FCompatibilityFixture Fixture;
		if (!Fixture.Initialize(192, true))
		{
			AddError(TEXT("Incremental compatibility requires a deep hierarchy fixture."));
			return false;
		}
		UControlRigRuntimeAsset* Rig = Fixture.Rig.Get();
		USkeletalMesh* Mesh = Fixture.Mesh.Get();
		URigHierarchy* Hierarchy = Rig ? Rig->GetHierarchy() : nullptr;
		URigHierarchyController* Controller = Hierarchy ? Hierarchy->GetController(true) : nullptr;
		if (!Rig || !Mesh || !Hierarchy || !Controller)
		{
			AddError(TEXT("Incremental compatibility requires rig, mesh, hierarchy, and controller fixtures."));
			return false;
		}
		int32 NumAssetLoads = 0;
		const int32 OriginalRigCount = CountControlRigObjects();
		const FDelegateHandle LoadedHandle = FCoreUObjectDelegates::OnAssetLoaded.AddLambda([&NumAssetLoads](UObject* Asset)
		{
			++NumAssetLoads;
		});
		ON_SCOPE_EXIT
		{
			FCoreUObjectDelegates::OnAssetLoaded.Remove(LoadedHandle);
		};
		FAnimGenOfflineControlRigCompatibilityValidator Validator(*Rig, *Mesh);
		Validator.Tick(0);
		TestFalse(TEXT("A zero operation budget does not complete validation"), Validator.IsComplete());
		Validator.Tick(128);
		TestFalse(TEXT("A deep hierarchy yields at an explicit operation budget"), Validator.IsComplete());
		Validator.Tick(65);
		TestFalse(TEXT("Parent chain validation also yields at the operation budget"), Validator.IsComplete());
		FinishCompatibility(Validator);
		TestTrue(TEXT("Incremental validation checks all user ancestors of the imported tip"), Validator.IsSuccessful());
		TestEqual(TEXT("Loaded metadata validation requests no asset loads"), NumAssetLoads, 0);
		TestEqual(TEXT("Loaded metadata validation constructs no Control Rig instances"), CountControlRigObjects(), OriginalRigCount);

		Controller->RemoveAllParents(FRigElementKey("Joint1", ERigElementType::Bone));
		FAnimGenOfflineControlRigCompatibilityValidator ChangedUserAncestor(*Rig, *Mesh);
		FinishCompatibility(ChangedUserAncestor);
		TestFalse(TEXT("A mismatched user ancestor of an imported tip is rejected"), ChangedUserAncestor.IsSuccessful());
		TestTrue(TEXT("The mismatched user ancestor is identified"), ChangedUserAncestor.GetError().ToString().Contains(TEXT("Joint1")));
		Controller->SetParent(FRigElementKey("Joint1", ERigElementType::Bone), FRigElementKey("Joint0", ERigElementType::Bone));

		FAnimGenOfflineControlRigCompatibilityValidator Canceled(*Rig, *Mesh);
		Canceled.Tick(1);
		Canceled.Cancel();
		FinishCompatibility(Canceled);
		TestTrue(TEXT("Canceled validation stays complete"), Canceled.IsComplete());
		TestFalse(TEXT("Canceled validation cannot succeed"), Canceled.IsSuccessful());

		FAnimGenOfflineControlRigCompatibilityValidator ChangedTopology(*Rig, *Mesh);
		ChangedTopology.Tick(1);
		Controller->AddBone("RigOnlyJoint", {}, FTransform::Identity, true, ERigBoneType::Imported);
		ChangedTopology.Tick();
		Validator.Tick();
		TestTrue(TEXT("A completed compatibility result is invalidated by later hierarchy changes"), Validator.IsMetadataUnavailable());
		TestFalse(TEXT("A completed compatibility result cannot remain successful after hierarchy changes"), Validator.IsSuccessful());
		TestTrue(TEXT("Hierarchy mutation invalidates work already performed"), ChangedTopology.IsMetadataUnavailable());
		TestFalse(TEXT("Hierarchy mutation cannot accept a partial result"), ChangedTopology.IsSuccessful());

		FAnimGenOfflineControlRigCompatibilityValidator ChangedMesh(*Rig, *Mesh);
		ChangedMesh.Tick(1);
		FPropertyChangedEvent PropertyChanged(nullptr);
		FCoreUObjectDelegates::OnObjectPropertyChanged.Broadcast(Mesh, PropertyChanged);
		ChangedMesh.Tick();
		TestTrue(TEXT("Mesh property mutation invalidates work already performed"), ChangedMesh.IsMetadataUnavailable());

		FAnimGenOfflineControlRigCompatibilityValidator ReplacedRig(*Rig, *Mesh);
		ReplacedRig.Tick(1);
		TMap<UObject*, UObject*> Replacements;
		Replacements.Add(Rig, nullptr);
		FCoreUObjectDelegates::OnObjectsReplaced.Broadcast(Replacements);
		ReplacedRig.Tick();
		TestTrue(TEXT("Rig replacement invalidates work already performed"), ReplacedRig.IsMetadataUnavailable());

		FAnimGenOfflineControlRigCompatibilityValidator ChangedSkeleton(*Rig, *Mesh);
		ChangedSkeleton.Tick(1);
		Mesh->SetSkeleton(nullptr);
		ChangedSkeleton.Tick();
		TestTrue(TEXT("Skeleton replacement invalidates work already performed"), ChangedSkeleton.IsMetadataUnavailable());
		return true;
	}

	// 1. Vary imported and user bone hierarchies across matching, missing, and mismatched ancestor scenarios.
	// 2. Verify incremental compatibility and diagnostics agree with final Control Rig authoring validation.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineIncrementalRigHierarchyParityTest,
		"Animation.AnimGenOffline.Core.Character.IncrementalRigCompatibility.HierarchyParity",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineIncrementalRigHierarchyParityTest::RunTest(const FString& Parameters)
	{
		FCompatibilityFixture Fixture;
		if (!Fixture.Initialize(3))
		{
			AddError(TEXT("Hierarchy parity requires a skeletal fixture."));
			return false;
		}
		UControlRigRuntimeAsset* Rig = Fixture.Rig.Get();
		USkeletalMesh* Mesh = Fixture.Mesh.Get();
		URigHierarchy* Hierarchy = Rig ? Rig->GetHierarchy() : nullptr;
		URigHierarchyController* Controller = Hierarchy ? Hierarchy->GetController(true) : nullptr;
		if (!Rig || !Mesh || !Hierarchy || !Controller)
		{
			AddError(TEXT("Hierarchy parity requires rig, mesh, hierarchy, and controller fixtures."));
			return false;
		}
		const FRigElementKey Root("Joint0", ERigElementType::Bone);
		const FRigElementKey Body("Joint1", ERigElementType::Bone);
		const FRigElementKey Tip("Joint2", ERigElementType::Bone);
		const FRigElementKey Helper = Controller->AddBone("RigOnlyJoint", Root, FTransform::Identity, true, ERigBoneType::Imported);
		Controller->AddBone("RigOnlyChild", Helper, FTransform::Identity, true, ERigBoneType::Imported);
		const auto CheckParity = [this, Rig, Mesh, Hierarchy](const TCHAR* Label, bool bExpectedSuccess)
		{
			if (!Rig || !Mesh || !Hierarchy)
			{
				AddError(TEXT("Hierarchy parity requires live fixture objects."));
				return;
			}
			FText ReferenceError;
			const bool bReferenceSuccess = IsRigHierarchyCompatible(*Hierarchy, Mesh->GetRefSkeleton(), ReferenceError);
			FAnimGenOfflineControlRigCompatibilityValidator Validator(*Rig, *Mesh);
			FinishCompatibility(Validator);
			TestTrue(Label, Validator.IsComplete());
			TestEqual(Label, Validator.IsSuccessful(), bExpectedSuccess);
			TestEqual(TEXT("Incremental hierarchy result matches final authoring validation"), Validator.IsSuccessful(), bReferenceSuccess);
			TestEqual(TEXT("Incremental hierarchy diagnostic matches final authoring validation"), Validator.GetError().ToString(), ReferenceError.ToString());
		};
		CheckParity(TEXT("Extra imported rig branches remain compatible"), true);
		Controller->SetParent(Tip, Root);
		CheckParity(TEXT("Conflicting shared parents are rejected"), false);
		Controller->SetParent(Tip, Body);
		Controller->RemoveAllParents(Helper);
		Controller->SetParent(Root, Helper);
		CheckParity(TEXT("A helper above the mesh root is rejected"), false);
		Controller->RemoveAllParents(Root);
		Controller->SetParent(Tip, Helper);
		CheckParity(TEXT("A helper inside the shared chain is rejected"), false);
		Controller->SetParent(Tip, Body);
		Controller->RemoveAllParents(Body);
		CheckParity(TEXT("A detached shared child is rejected"), false);
		Controller->SetParent(Body, Root);
		CheckParity(TEXT("Restored hierarchy is accepted"), true);
		Hierarchy->Reset();
		Controller->AddBone("UnrelatedJoint", {}, FTransform::Identity, true, ERigBoneType::Imported);
		CheckParity(TEXT("A rig with no mapped imported bones is rejected"), false);
		Controller->AddBone("Joint0", {}, FTransform::Identity);
		CheckParity(TEXT("A matching user bone alone cannot establish compatibility"), false);
		return true;
	}

	// 1. Validate unavailable events and hierarchy metadata, missing Backwards Solve, and mixed Auto resolution candidates.
	// 2. Verify independent results, actionable unknown metadata diagnostics, explicit selection requirements, and mutation invalidation.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineIncrementalRigMetadataTest,
		"Animation.AnimGenOffline.Core.Character.IncrementalRigCompatibility.MetadataUnavailable",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineIncrementalRigMetadataTest::RunTest(const FString& Parameters)
	{
		FCompatibilityFixture Fixture;
		if (!Fixture.Initialize(1))
		{
			AddError(TEXT("Rig metadata validation requires a skeletal fixture."));
			return false;
		}
		UControlRigRuntimeAsset* Rig = Fixture.Rig.Get();
		USkeletalMesh* Mesh = Fixture.Mesh.Get();
		UPackage* Package = Fixture.Package.Get();
		if (!Rig || !Mesh || !Package)
		{
			AddError(TEXT("Rig metadata validation requires rig, mesh, and package fixtures."));
			return false;
		}
		Rig->GetSupportedEventNames().Reset();
		FAnimGenOfflineControlRigCompatibilityValidator MissingEvents(*Rig, *Mesh);
		FinishCompatibility(MissingEvents);
		TestTrue(TEXT("Empty event metadata is unavailable rather than incompatible"), MissingEvents.IsMetadataUnavailable());
		TestTrue(TEXT("Unavailable metadata gives an actionable compile and save diagnostic"), MissingEvents.GetError().ToString().Contains(TEXT("Compile and save")));
		Rig->GetSupportedEventNames().Add(FRigUnit_BeginExecution::EventName);
		FAnimGenOfflineControlRigCompatibilityValidator MissingBackwardsSolve(*Rig, *Mesh);
		FinishCompatibility(MissingBackwardsSolve);
		TestTrue(TEXT("Known events without Backwards Solve complete validation"), MissingBackwardsSolve.IsComplete());
		TestFalse(TEXT("Known events without Backwards Solve are incompatible"), MissingBackwardsSolve.IsSuccessful());
		TestFalse(TEXT("Known events without Backwards Solve are not unavailable metadata"), MissingBackwardsSolve.IsMetadataUnavailable());
		TestTrue(TEXT("Hierarchy compatibility remains independently known without Backwards Solve"), MissingBackwardsSolve.GetHierarchyCompatibility().IsSet());
		TestTrue(TEXT("A matching hierarchy remains compatible without Backwards Solve"), MissingBackwardsSolve.GetHierarchyCompatibility().Get(false));
		TestFalse(TEXT("The separate Backwards Solve result fails"), MissingBackwardsSolve.GetBackwardsSolveSupport().Get(true));
		Rig->GetSupportedEventNames().Reset();
		Rig->GetSupportedEventNames().Add(FRigUnit_InverseExecution::EventName);
		Rig->SetHierarchy(nullptr);
		FAnimGenOfflineControlRigCompatibilityValidator MissingHierarchy(*Rig, *Mesh);
		FinishCompatibility(MissingHierarchy);
		TestTrue(TEXT("Missing hierarchy is unavailable metadata"), MissingHierarchy.IsMetadataUnavailable());

		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		ON_SCOPE_EXIT
		{
			Registry.PackageDeleted(Package);
		};
		const TStrongObjectPtr<UControlRigRuntimeAsset> ValidRigGuard(NewObject<UControlRigRuntimeAsset>(Package, "ValidRig", RF_Public));
		UControlRigRuntimeAsset* ValidRig = ValidRigGuard.Get();
		if (!ValidRig)
		{
			AddError(TEXT("Auto metadata validation requires a compatible candidate."));
			return false;
		}
		URigHierarchy* ValidHierarchy = NewObject<URigHierarchy>(ValidRig);
		URigHierarchyController* ValidController = ValidHierarchy ? ValidHierarchy->GetController(true) : nullptr;
		if (!ValidHierarchy || !ValidController)
		{
			AddError(TEXT("The compatible candidate requires a hierarchy controller."));
			return false;
		}
		ValidController->AddBone("Joint0", {}, FTransform::Identity, true, ERigBoneType::Imported);
		ValidRig->SetHierarchy(ValidHierarchy);
		ValidRig->GetSupportedEventNames().Add(FRigUnit_InverseExecution::EventName);
		ValidRig->SetPreviewSkeletalMesh(Mesh);
		Registry.AssetCreated(Mesh);
		Registry.AssetCreated(Rig);
		Registry.AssetCreated(ValidRig);
		FAnimGenOfflineCharacterSettings Settings;
		Settings.SkeletalMeshPath = FSoftObjectPath(Mesh);
		Settings.RigSelection = EAnimGenOfflineRigSelection::Auto;
		Settings.bSetupLayeredControlRig = true;
		FAnimGenOfflineCharacterRigResolver AutoResolver(Settings, nullptr);
		for (int32 TickIndex = 0; TickIndex < 16 && !AutoResolver.IsComplete(); ++TickIndex)
		{
			AutoResolver.Tick();
		}
		TestTrue(TEXT("Auto completes with an unknown metadata diagnostic"), AutoResolver.IsComplete());
		TestFalse(TEXT("Auto cannot choose a valid candidate while another same tier candidate is unknown"), AutoResolver.IsSuccessful());
		TestTrue(TEXT("Auto does not silently fall back to FK"), AutoResolver.GetResolvedRig().IsNull());
		TestEqual(TEXT("Auto retains the known compatible candidate for explicit selection"), AutoResolver.GetCandidates().Num(), 1);
		TestTrue(TEXT("Auto identifies the unavailable candidate"), AutoResolver.GetError().ToString().Contains(Rig->GetPathName()));

		Settings.RigSelection = EAnimGenOfflineRigSelection::Explicit;
		Settings.ControlRigAssetPath = FSoftObjectPath(Rig);
		FAnimGenOfflineCharacterRigResolver ExplicitResolver(Settings, nullptr);
		for (int32 TickIndex = 0; TickIndex < 8 && !ExplicitResolver.IsComplete(); ++TickIndex)
		{
			ExplicitResolver.Tick();
		}
		TestFalse(TEXT("Explicit selection cannot accept unknown metadata"), ExplicitResolver.IsSuccessful());
		TestTrue(TEXT("Explicit unknown metadata stays actionable"), ExplicitResolver.GetError().ToString().Contains(TEXT("Compile and save")));
		Settings.RigSelection = EAnimGenOfflineRigSelection::Auto;
		FAnimGenOfflineCharacterRigResolver ChangedAutoCandidateResolver(Settings, nullptr);
		for (int32 TickIndex = 0; TickIndex < 16 && ChangedAutoCandidateResolver.GetCandidates().IsEmpty() && !ChangedAutoCandidateResolver.IsComplete(); ++TickIndex)
		{
			ChangedAutoCandidateResolver.Tick();
		}
		TestEqual(TEXT("A compatible candidate has been validated before its tier is published"), ChangedAutoCandidateResolver.GetCandidates().Num(), 1);
		ValidHierarchy->Reset();
		for (int32 TickIndex = 0; TickIndex < 16 && !ChangedAutoCandidateResolver.IsComplete(); ++TickIndex)
		{
			ChangedAutoCandidateResolver.Tick();
		}
		TestTrue(TEXT("Candidate mutation completes with a diagnostic"), ChangedAutoCandidateResolver.IsComplete());
		TestFalse(TEXT("Candidate mutation before publication cannot keep a partial successful result"), ChangedAutoCandidateResolver.IsSuccessful());
		TestTrue(TEXT("Candidate mutation diagnostic identifies the previously validated rig"), ChangedAutoCandidateResolver.GetError().ToString().Contains(ValidRig->GetPathName()));
		Registry.AssetDeleted(ValidRig);
		Settings.RigSelection = EAnimGenOfflineRigSelection::Auto;
		FAnimGenOfflineCharacterRigResolver AutoUnknownOnlyResolver(Settings, nullptr);
		for (int32 TickIndex = 0; TickIndex < 16 && !AutoUnknownOnlyResolver.IsComplete(); ++TickIndex)
		{
			AutoUnknownOnlyResolver.Tick();
		}
		TestTrue(TEXT("Unknown only Auto resolution completes"), AutoUnknownOnlyResolver.IsComplete());
		TestFalse(TEXT("Unknown only Auto resolution cannot fall back to FK"), AutoUnknownOnlyResolver.IsSuccessful());
		return true;
	}
	// 1. Copy a rig hierarchy within a time budget and compare it in a background task.
	// 2. Verify results publish on a later game thread tick and match incremental validation, then test mutation and cancellation.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAsyncRigCompatibilityTest,
		"Animation.AnimGenOffline.Core.Character.AsyncRigCompatibility",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineAsyncRigCompatibilityTest::RunTest(const FString& Parameters)
	{
		FCompatibilityFixture Fixture;
		if (!Fixture.Initialize(192, true))
		{
			AddError(TEXT("Background compatibility requires a deep hierarchy fixture."));
			return false;
		}
		UControlRigRuntimeAsset* Rig = Fixture.Rig.Get();
		USkeletalMesh* Mesh = Fixture.Mesh.Get();
		URigHierarchy* Hierarchy = Rig ? Rig->GetHierarchy() : nullptr;
		URigHierarchyController* Controller = Hierarchy ? Hierarchy->GetController(true) : nullptr;
		if (!Rig || !Mesh || !Hierarchy || !Controller)
		{
			AddError(TEXT("Background compatibility requires rig, mesh, hierarchy, and controller fixtures."));
			return false;
		}
		const auto CheckParity = [this, Rig, Mesh]()
		{
			FAnimGenOfflineControlRigCompatibilityValidator Reference(*Rig, *Mesh);
			FinishCompatibility(Reference);
			const bool bReferenceSuccess = Reference.IsSuccessful();
			const FText ReferenceError = Reference.GetError();
			FAnimGenOfflineControlRigCompatibilityValidator Validator(*Rig, *Mesh, true);
			Validator.Tick(MAX_int32, 0.0);
			TestFalse(TEXT("A zero time budget leaves hierarchy copying pending"), Validator.IsComplete());
			Validator.Tick(1);
			TestTrue(TEXT("Backwards Solve completes before hierarchy copying"), Validator.GetBackwardsSolveSupport().IsSet());
			TestFalse(TEXT("Hierarchy remains pending after the first bounded snapshot step"), Validator.IsComplete());
			for (int32 TickIndex = 0; TickIndex < 512 && !Validator.IsComplete(); ++TickIndex)
			{
				Validator.Tick(128);
				FPlatformProcess::SleepNoStats(0.001f);
			}
			TestTrue(TEXT("Background comparison completes"), Validator.IsComplete());
			TestEqual(TEXT("Background comparison matches incremental metadata validation"), Validator.IsSuccessful(), bReferenceSuccess);
			TestEqual(TEXT("Background diagnostics match incremental metadata validation"), Validator.GetError().ToString(), ReferenceError.ToString());
		};
		CheckParity();
		Controller->RemoveAllParents(FRigElementKey("Joint1", ERigElementType::Bone));
		CheckParity();
		Controller->SetParent(FRigElementKey("Joint1", ERigElementType::Bone), FRigElementKey("Joint0", ERigElementType::Bone));
		Rig->GetSupportedEventNames().Reset();
		Rig->GetSupportedEventNames().Add(FRigUnit_BeginExecution::EventName);
		CheckParity();
		Rig->GetSupportedEventNames().Reset();
		Rig->GetSupportedEventNames().Add(FRigUnit_InverseExecution::EventName);
		FAnimGenOfflineControlRigCompatibilityValidator ChangedSnapshot(*Rig, *Mesh, true);
		ChangedSnapshot.Tick(1024);
		TestFalse(TEXT("Background results are published on a later game thread tick"), ChangedSnapshot.IsComplete());
		Controller->RemoveAllParents(FRigElementKey("Joint1", ERigElementType::Bone));
		ChangedSnapshot.Tick();
		TestTrue(TEXT("Changes during background work invalidate its result"), ChangedSnapshot.IsInvalidated());
		TestFalse(TEXT("A stale background result cannot report success"), ChangedSnapshot.IsSuccessful());
		Controller->SetParent(FRigElementKey("Joint1", ERigElementType::Bone), FRigElementKey("Joint0", ERigElementType::Bone));
		FAnimGenOfflineControlRigCompatibilityValidator Canceled(*Rig, *Mesh, true);
		Canceled.Tick(1024);
		Canceled.Cancel();
		Canceled.Tick();
		TestTrue(TEXT("Canceled background checking remains complete"), Canceled.IsComplete());
		TestFalse(TEXT("Canceled background checking cannot publish success"), Canceled.IsSuccessful());
		return true;
	}

	// 1. Check explicit and automatic retargeters across compatible skeletons, changed poses, invalid chains, and unusable stacks.
	// 2. Verify independent checklist results, processor execution, staged construction reuse, invalidation, and synchronous parity.
	// 3. Cancel dialog initialization after confirming failed configurations recover when corrected.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineRetargeterValidationChecklistTest,
		"Animation.AnimGenOffline.Core.Character.RetargeterValidationChecklist",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineRetargeterValidationChecklistTest::RunTest(const FString& Parameters)
	{
		FCompatibilityFixture Fixture;
		if (!Fixture.Initialize(3))
		{
			AddError(TEXT("Retargeter validation requires a skeletal fixture."));
			return false;
		}
		USkeletalMesh* CharacterMesh = Fixture.Mesh.Get();
		UPackage* Package = Fixture.Package.Get();
		const UAnimGenOfflineRegressionGenerator* Generator = GetDefault<UAnimGenOfflineRegressionGenerator>();
		USkeletalMesh* GenerationMesh = Generator ? Cast<USkeletalMesh>(Generator->GetGenerationSkeletalMeshPath().TryLoad()) : nullptr;
		if (!CharacterMesh || !Package || !GenerationMesh)
		{
			AddError(TEXT("Retargeter validation requires loaded generation and character meshes."));
			return false;
		}
		const TStrongObjectPtr<UIKRigDefinition> GenerationRigGuard(NewObject<UIKRigDefinition>(Package, "GenerationIKRig", RF_Public));
		const TStrongObjectPtr<UIKRigDefinition> CharacterRigGuard(NewObject<UIKRigDefinition>(Package, "CharacterIKRig", RF_Public));
		const TStrongObjectPtr<UIKRetargeter> ForwardGuard(NewObject<UIKRetargeter>(Package, "ForwardRetargeter", RF_Public));
		const TStrongObjectPtr<UIKRetargeter> ReverseGuard(NewObject<UIKRetargeter>(Package, "ReverseRetargeter", RF_Public));
		UIKRigDefinition* GenerationRig = GenerationRigGuard.Get();
		UIKRigDefinition* CharacterRig = CharacterRigGuard.Get();
		UIKRetargeter* Forward = ForwardGuard.Get();
		UIKRetargeter* Reverse = ReverseGuard.Get();
		if (!GenerationRig || !CharacterRig || !Forward || !Reverse)
		{
			AddError(TEXT("Retargeter validation requires IK Rig and override fixtures."));
			return false;
		}
		const UIKRigController* GenerationController = UIKRigController::GetController(GenerationRig);
		const UIKRigController* CharacterController = UIKRigController::GetController(CharacterRig);
		const UIKRetargeterController* ForwardController = UIKRetargeterController::GetController(Forward);
		const UIKRetargeterController* ReverseController = UIKRetargeterController::GetController(Reverse);
		if (!GenerationController || !CharacterController || !ForwardController || !ReverseController ||
			!GenerationController->SetSkeletalMesh(GenerationMesh) || !CharacterController->SetSkeletalMesh(CharacterMesh))
		{
			AddError(TEXT("Retargeter validation requires initialized controllers."));
			return false;
		}
		GenerationRig->SetPreviewMesh(GenerationMesh, false);
		CharacterRig->SetPreviewMesh(CharacterMesh, false);
		GenerationController->AddRetargetChain("Body", GenerationMesh->GetRefSkeleton().GetBoneName(0), GenerationMesh->GetRefSkeleton().GetBoneName(0), NAME_None);
		CharacterController->AddRetargetChain("Body", "Joint0", "Joint2", NAME_None);
		ForwardController->SetIKRig(ERetargetSourceOrTarget::Source, GenerationRig);
		ForwardController->SetIKRig(ERetargetSourceOrTarget::Target, CharacterRig);
		ReverseController->SetIKRig(ERetargetSourceOrTarget::Source, CharacterRig);
		ReverseController->SetIKRig(ERetargetSourceOrTarget::Target, GenerationRig);
		ForwardController->AddRetargetOp(FIKRetargetFKChainsOp::StaticStruct());
		ReverseController->AddRetargetOp(FIKRetargetFKChainsOp::StaticStruct());
		ForwardController->AutoMapChains(EAutoMapChainType::Exact, true);
		ReverseController->AutoMapChains(EAutoMapChainType::Exact, true);
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		Registry.AssetCreated(CharacterMesh);
		Registry.AssetCreated(GenerationRig);
		Registry.AssetCreated(CharacterRig);
		Registry.AssetCreated(Forward);
		Registry.AssetCreated(Reverse);
		ON_SCOPE_EXIT
		{
			Registry.PackageDeleted(Package);
		};
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = MakeShared<SAnimGenOfflineAddCharacterDialog>();
		Dialog->SelectedClass = UAnimGenOfflineRegressionGenerator::StaticClass();
		Dialog->Options.SkeletalMeshPath = FSoftObjectPath(CharacterMesh);
		Dialog->Options.ForwardRetargeterPath = FSoftObjectPath(Forward);
		Dialog->Options.ReverseRetargeterPath = FSoftObjectPath(Reverse);
		Dialog->Options.bSetupLayeredControlRig = false;
		Dialog->bAsyncInitialization = true;
		Dialog->InitializationStage = SAnimGenOfflineAddCharacterDialog::EInitializationStage::LoadRigs;
		const auto FinishRetargeters = [this, Dialog]()
		{
			Dialog->RefreshRetargeterValidation();
			Dialog->ApplyQueuedInitialization();
			for (int32 TickIndex = 0; TickIndex < 1024 && !Dialog->bRetargetersValidated; ++TickIndex)
			{
				Dialog->TickRetargeterValidation();
				FPlatformProcess::SleepNoStats(0.001f);
			}
			TestTrue(TEXT("Independent retargeter checking completes"), Dialog->bRetargetersValidated);
		};
		using ECheck = SAnimGenOfflineAddCharacterDialog::ECharacterValidationCheck;
		using EState = SAnimGenOfflineAddCharacterDialog::ECharacterValidationState;
		FinishRetargeters();
		TestTrue(TEXT("Retargeter overrides pass before overall rig initialization completes"), Dialog->bInitializing && Dialog->GetCharacterValidationResult(ECheck::Retargeters).State == EState::Passed);
		FText ReferenceError;
		TestTrue(TEXT("Background success matches direct validation"), ValidateRetargetMeshes(*Forward, *GenerationMesh, *CharacterMesh, ReferenceError));
		CharacterController->SetRetargetChainStartBone("Body", "Joint2");
		CharacterController->SetRetargetChainEndBone("Body", "Joint0");
		FinishRetargeters();
		TestTrue(TEXT("Invalid parent chains fail the retargeter checklist"), Dialog->GetCharacterValidationResult(ECheck::Retargeters).State == EState::Failed);
		TestTrue(TEXT("Chain failure appears in the issues area during other validation"), Dialog->GetCharacterValidationError().ToString().Contains(TEXT("Body")));
		TestFalse(TEXT("Background failure matches direct validation"), ValidateRetargetMeshes(*Forward, *GenerationMesh, *CharacterMesh, ReferenceError));
		CharacterController->SetRetargetChainStartBone("Body", "Joint0");
		CharacterController->SetRetargetChainEndBone("Body", "Joint2");
		FinishRetargeters();
		TestTrue(TEXT("Corrected chains recover retargeter compatibility"), Dialog->GetCharacterValidationResult(ECheck::Retargeters).State == EState::Passed);
		Dialog->Options.ForwardRetargeterPath.Reset();
		Dialog->Options.ReverseRetargeterPath.Reset();
		FinishRetargeters();
		TestTrue(TEXT("Unknown automatic skeleton templates fail before asset generation"), Dialog->GetCharacterValidationResult(ECheck::Retargeters).State == EState::Failed);
		TestTrue(TEXT("Automatic failure identifies the unsupported mesh"), Dialog->GetCharacterValidationError().ToString().Contains(CharacterMesh->GetName()));
		Dialog->Options.SkeletalMeshPath = FSoftObjectPath(GenerationMesh);
		FinishRetargeters();
		TestTrue(TEXT("Compatible skeletons pass without creating retargeters"), Dialog->GetCharacterValidationResult(ECheck::Retargeters).State == EState::Passed);
		const TStrongObjectPtr<USkeletalMesh> ChangedPoseMeshGuard(NewObject<USkeletalMesh>(Package, "ChangedPoseMesh", RF_Public));
		USkeletalMesh* ChangedPoseMesh = ChangedPoseMeshGuard.Get();
		USkeleton* GenerationSkeleton = GenerationMesh->GetSkeleton();
		if (!ChangedPoseMesh || !GenerationSkeleton)
		{
			AddError(TEXT("Reference pose validation requires a mesh and generation skeleton."));
			Dialog->CancelInitialization();
			return false;
		}
		ChangedPoseMesh->SetSkeleton(GenerationSkeleton);
		ChangedPoseMesh->GetRefSkeleton() = GenerationMesh->GetRefSkeleton();
		FTransform ChangedRootPose = ChangedPoseMesh->GetRefSkeleton().GetRefBonePose()[0];
		ChangedRootPose.AddToTranslation(FVector(0.0, 0.0, 1.0));
		{
			FReferenceSkeletonModifier Modifier(ChangedPoseMesh->GetRefSkeleton(), GenerationSkeleton);
			Modifier.UpdateRefPoseTransform(0, ChangedRootPose);
		}
		Registry.AssetCreated(ChangedPoseMesh);
		TestFalse(TEXT("A changed mesh reference pose cannot use generated transforms directly"),
			CanUseReferencePoseDirectly(GenerationMesh->GetRefSkeleton(), ChangedPoseMesh->GetRefSkeleton()));
		Dialog->Options.SkeletalMeshPath = FSoftObjectPath(ChangedPoseMesh);
		FinishRetargeters();
		TestTrue(TEXT("Meshes sharing a skeleton still validate generated retargeters when their reference poses differ"),
			Dialog->GetCharacterValidationResult(ECheck::Retargeters).State == EState::Passed &&
			Dialog->GetCharacterValidationResult(ECheck::Retargeters).Detail.ToString().Contains(TEXT("generated")));
		const FSoftObjectPath TargetMeshPath(TEXT("/AnimGenOffline/Characters/UE4_Mannequin/Meshes/SKM_UE4_Mannequin.SKM_UE4_Mannequin"));
		USkeletalMesh* TargetMesh = Cast<USkeletalMesh>(TargetMeshPath.TryLoad());
		if (!TargetMesh)
		{
			AddError(TEXT("Automatic feasibility requires the shipped UE4 mannequin skeleton fixture."));
			Dialog->CancelInitialization();
			return false;
		}
		USkinnedAsset* CompilationAssets[] = {TargetMesh};
		FSkinnedAssetCompilingManager::Get().FinishCompilation(CompilationAssets);
		Dialog->Options.SkeletalMeshPath = TargetMeshPath;
		FinishRetargeters();
		TestTrue(TEXT("Automatic retargeters pass after construction and processor validation"), Dialog->GetCharacterValidationResult(ECheck::Retargeters).State == EState::Passed);
		TestTrue(TEXT("Automatic success identifies the reference pose check"), Dialog->GetCharacterValidationResult(ECheck::Retargeters).Detail.ToString().Contains(TEXT("reference pose")));
		TestTrue(TEXT("Temporary validation preserves empty forward and reverse overrides"), Dialog->Options.ForwardRetargeterPath.IsNull() && Dialog->Options.ReverseRetargeterPath.IsNull());
		FAnimGenOfflineRetargetCache* Cache = FAnimGenOfflineModule::GetRetargetCache();
		if (!Cache)
		{
			AddError(TEXT("Automatic validation requires the shared retarget cache."));
			Dialog->CancelInitialization();
			return false;
		}
		const FAnimGenOfflineRetargetPair* Pair = Cache->GetOrBuild(GenerationMesh, TargetMesh, Generator->GetRetargetChainPatches());
		UIKRigDefinition* AutomaticRig = Pair ? Pair->GenerationIKRig.Get() : nullptr;
		UIKRetargeter* AutomaticForward = Pair ? Pair->ForwardRetargeter.Get() : nullptr;
		UIKRetargeter* AutomaticReverse = Pair ? Pair->ReverseRetargeter.Get() : nullptr;
		const UIKRigController* AutomaticController = AutomaticRig ? UIKRigController::GetController(AutomaticRig) : nullptr;
		if (!Pair || !AutomaticRig || !AutomaticForward || !AutomaticReverse || !AutomaticController || AutomaticRig->GetRetargetChains().IsEmpty())
		{
			AddError(TEXT("Automatic validation requires two generated retargeters and mapped chains."));
			Dialog->CancelInitialization();
			return false;
		}
		TestTrue(TEXT("Automatic validation creates no asset packages"), AutomaticForward->GetOutermost() == GetTransientPackage() && AutomaticReverse->GetOutermost() == GetTransientPackage());
		TestTrue(TEXT("Forward automatic reference pose can execute"), ValidateRetargetProcessor(*AutomaticForward, *GenerationMesh, *TargetMesh, ReferenceError));
		TestTrue(TEXT("Reverse automatic reference pose can execute"), ValidateRetargetProcessor(*AutomaticReverse, *TargetMesh, *GenerationMesh, ReferenceError));
		const FBoneChain* MultiBoneChain = AutomaticRig->GetRetargetChains().FindByPredicate([](const FBoneChain& Chain)
		{
			return Chain.StartBone.BoneName != Chain.EndBone.BoneName;
		});
		if (!MultiBoneChain)
		{
			AddError(TEXT("Generated chain validation requires a chain with distinct endpoints."));
			Dialog->CancelInitialization();
			return false;
		}
		const FBoneChain SavedChain = *MultiBoneChain;
		AutomaticController->SetRetargetChainStartBone(SavedChain.ChainName, SavedChain.EndBone.BoneName);
		AutomaticController->SetRetargetChainEndBone(SavedChain.ChainName, SavedChain.StartBone.BoneName);
		FinishRetargeters();
		TestTrue(TEXT("Invalid generated chains fail automatic validation"), Dialog->GetCharacterValidationResult(ECheck::Retargeters).State == EState::Failed);
		TestTrue(TEXT("Generated chain errors appear in the issues area"), Dialog->GetCharacterValidationError().ToString().Contains(SavedChain.ChainName.ToString()));
		AutomaticController->SetRetargetChainStartBone(SavedChain.ChainName, SavedChain.StartBone.BoneName);
		AutomaticController->SetRetargetChainEndBone(SavedChain.ChainName, SavedChain.EndBone.BoneName);
		FinishRetargeters();
		TestTrue(TEXT("Corrected generated chains recover automatic validation"), Dialog->GetCharacterValidationResult(ECheck::Retargeters).State == EState::Passed);
		Dialog->Options.ForwardRetargeterPath = FSoftObjectPath(AutomaticForward);
		FinishRetargeters();
		TestTrue(TEXT("A forward override and automatic reverse direction both validate"), Dialog->GetCharacterValidationResult(ECheck::Retargeters).State == EState::Passed);
		Dialog->Options.ForwardRetargeterPath.Reset();
		Dialog->bAsyncInitialization = false;
		Dialog->ValidateSelectedRetargeters();
		TestTrue(TEXT("Synchronous automatic validation agrees with background checking"), Dialog->GetCharacterValidationResult(ECheck::Retargeters).State == EState::Passed);
		FAnimGenOfflineRetargetCache StagedCache;
		bool bBuildComplete = true;
		const FAnimGenOfflineRetargetPair* StagedPair = StagedCache.TickBuild(GenerationMesh, TargetMesh, Generator->GetRetargetChainPatches(), bBuildComplete);
		if (!StagedPair)
		{
			AddError(TEXT("Incremental retarget construction requires a pending pair."));
			Dialog->CancelInitialization();
			return false;
		}
		TestFalse(TEXT("One construction tick does not build both retargeters"), bBuildComplete);
		TestFalse(TEXT("An incomplete pair cannot report compatibility"), StagedPair->bIsValid);
		const FAnimGenOfflineRetargetPair* CompletedPair = StagedCache.GetOrBuild(GenerationMesh, TargetMesh, Generator->GetRetargetChainPatches());
		TestTrue(TEXT("A generation request can finish and reuse pending construction"), CompletedPair && CompletedPair == StagedPair && CompletedPair->bIsValid);
		StagedCache.Invalidate(GenerationMesh);
		StagedPair = StagedCache.TickBuild(GenerationMesh, TargetMesh, Generator->GetRetargetChainPatches(), bBuildComplete);
		TestFalse(TEXT("Invalidation starts a fresh staged build"), bBuildComplete);
		StagedCache.Invalidate(TargetMesh);
		CompletedPair = StagedCache.GetOrBuild(GenerationMesh, TargetMesh, Generator->GetRetargetChainPatches());
		TestTrue(TEXT("Incomplete construction can be invalidated and rebuilt"), CompletedPair && CompletedPair->bIsValid);
		ForwardController->RemoveAllOps();
		TestFalse(TEXT("A retargeter without an operation stack cannot pass processor validation"), ValidateRetargetProcessor(*Forward, *GenerationMesh, *CharacterMesh, ReferenceError));
		TestFalse(TEXT("Processor failure supplies an explanation"), ReferenceError.IsEmpty());
		Dialog->Options.SkeletalMeshPath = FSoftObjectPath(CharacterMesh);
		Dialog->Options.ForwardRetargeterPath = FSoftObjectPath(Forward);
		Dialog->Options.ReverseRetargeterPath = FSoftObjectPath(Reverse);
		Dialog->bAsyncInitialization = true;
		FinishRetargeters();
		TestTrue(TEXT("An override with an unusable stack fails the checklist"), Dialog->GetCharacterValidationResult(ECheck::Retargeters).State == EState::Failed);
		TestFalse(TEXT("Override processor failure appears in the issues area"), Dialog->GetCharacterValidationError().IsEmpty());
		Dialog->bAsyncInitialization = false;
		Dialog->ValidateSelectedRetargeters();
		TestTrue(TEXT("Synchronous validation rejects an unusable override too"), Dialog->GetCharacterValidationResult(ECheck::Retargeters).State == EState::Failed);
		Dialog->CancelInitialization();
		return true;
	}

	// 1. Check mesh, skeleton, Backwards Solve, and rig hierarchy states while resolution is pending and after it completes.
	// 2. Mutate topology, metadata, events, mesh, and child components to verify independent failures, recovery, and cache invalidation.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCharacterValidationChecklistTest,
		"Animation.AnimGenOffline.Core.Character.ValidationChecklist",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineCharacterValidationChecklistTest::RunTest(const FString& Parameters)
	{
		AddExpectedMessagePlain(TEXT("Skeletal Mesh asset 'Mesh' has no render data"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

		FCompatibilityFixture Fixture;
		if (!Fixture.Initialize(3))
		{
			AddError(TEXT("Character validation requires a skeletal fixture."));
			return false;
		}
		USkeletalMesh* Mesh = Fixture.Mesh.Get();
		USkeleton* Skeleton = Fixture.Skeleton.Get();
		UControlRigRuntimeAsset* Rig = Fixture.Rig.Get();
		URigHierarchy* Hierarchy = Rig ? Rig->GetHierarchy() : nullptr;
		URigHierarchyController* Controller = Hierarchy ? Hierarchy->GetController(true) : nullptr;
		if (!Mesh || !Skeleton || !Rig || !Hierarchy || !Controller)
		{
			AddError(TEXT("Character validation requires live mesh, skeleton, rig, and controller objects."));
			return false;
		}
		using ECheck = SAnimGenOfflineAddCharacterDialog::ECharacterValidationCheck;
		using EState = SAnimGenOfflineAddCharacterDialog::ECharacterValidationState;
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = MakeShared<SAnimGenOfflineAddCharacterDialog>();
		Dialog->FavoriteEnvironment = MakeShared<FAnimGenOfflineCharacterFavoriteEnvironment>();
		Dialog->FavoriteEnvironment->IsAssetAvailable = [Mesh](const FSoftObjectPath& Path, bool bSkeletalMesh)
		{
			return Path.ResolveObject() == Mesh;
		};
		Dialog->Options.SkeletalMeshPath = FSoftObjectPath(Mesh);
		Dialog->Options.bSetupLayeredControlRig = true;
		Dialog->Options.RigSelection = EAnimGenOfflineRigSelection::Explicit;
		Dialog->Options.ControlRigAssetPath = FSoftObjectPath(Rig);
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		Registry.AssetCreated(Mesh);
		Registry.AssetCreated(Rig);
		ON_SCOPE_EXIT
		{
			Registry.PackageDeleted(Fixture.Package.Get());
		};
		Dialog->bAsyncInitialization = true;
		Dialog->InitializationStage = SAnimGenOfflineAddCharacterDialog::EInitializationStage::LoadRigs;
		Dialog->StartCharacterValidation();
		const auto FinishValidation = [Dialog]()
		{
			for (int32 TickIndex = 0; TickIndex < 512; ++TickIndex)
			{
				Dialog->TickCharacterValidation(0.0f);
				if (Dialog->bInitializing)
				{
					Dialog->TickInitialization(0.0f);
				}
				if (!Dialog->bInitializing && !Dialog->bValidationRefreshQueued &&
					(!Dialog->CharacterValidationRig || Dialog->CharacterValidationRig->IsComplete()))
				{
					break;
				}
				FPlatformProcess::SleepNoStats(0.001f);
			}
		};
		const UClass* SelectedGeneratorClass = Dialog->SelectedClass.Get();
		if (SelectedGeneratorClass)
		{
			TestTrue(TEXT("Generator defaults are observed by retarget validation"), Dialog->IsCharacterRetargetObject(SelectedGeneratorClass->GetDefaultObject(false)));
		}
		TestTrue(TEXT("Loaded mesh passes"), Dialog->GetCharacterValidationResult(ECheck::SkeletalMesh).State == EState::Passed);
		TestTrue(TEXT("Assigned skeleton and bones pass"), Dialog->GetCharacterValidationResult(ECheck::Skeleton).State == EState::Passed);
		TestTrue(TEXT("A loaded rig starts checking"), Dialog->GetCharacterValidationResult(ECheck::BackwardsSolve).State == EState::Checking);
		Dialog->bInitializing = true;
		Dialog->TickCharacterValidation(0.0f);
		TestTrue(TEXT("Mesh passes while rig resolution remains pending"), Dialog->GetCharacterValidationResult(ECheck::SkeletalMesh).State == EState::Passed);
		TestTrue(TEXT("Skeleton passes while rig resolution remains pending"), Dialog->GetCharacterValidationResult(ECheck::Skeleton).State == EState::Passed);
		TestTrue(TEXT("Backwards Solve passes before the hierarchy result is published"), Dialog->GetCharacterValidationResult(ECheck::BackwardsSolve).State == EState::Passed);
		TestTrue(TEXT("Hierarchy reports checking while its background result is pending"), Dialog->GetCharacterValidationResult(ECheck::RigCompatibility).State == EState::Checking);
		FinishValidation();
		TestTrue(TEXT("Known Backwards Solve passes"), Dialog->GetCharacterValidationResult(ECheck::BackwardsSolve).State == EState::Passed);
		TestTrue(TEXT("Matching imported bone hierarchy passes"), Dialog->GetCharacterValidationResult(ECheck::RigCompatibility).State == EState::Passed);
		if (Dialog->InitializationRigResolver && Dialog->InitializationRigResolver->IsSuccessful())
		{
			TestTrue(TEXT("The checklist reuses the rig resolver's completed check"), Dialog->CharacterValidationRig == Dialog->InitializationRigResolver->GetResolvedValidator());
		}

		Dialog->CharacterValidationRig = MakeShared<FAnimGenOfflineControlRigCompatibilityValidator>(*Rig, *Mesh);
		Dialog->CharacterValidationRig->Tick(1);
		Controller->AddBone("ExtraHelper", {}, FTransform::Identity, true, ERigBoneType::User);
		Dialog->TickCharacterValidation(0.0f);
		TestTrue(TEXT("Topology changes during pending validation queue another check"), Dialog->bValidationRefreshQueued);
		FinishValidation();
		TestTrue(TEXT("Pending invalidation recovers without user reselection"), Dialog->GetCharacterValidationResult(ECheck::RigCompatibility).State == EState::Passed);

		Rig->SetHierarchy(nullptr);
		Dialog->TickCharacterValidation(0.0f);
		TestTrue(TEXT("Disappearing metadata invalidates an already known hierarchy"), Dialog->bValidationRefreshQueued);
		Rig->SetHierarchy(Hierarchy);
		FinishValidation();
		TestTrue(TEXT("Restored hierarchy metadata recovers validation"), Dialog->GetCharacterValidationResult(ECheck::RigCompatibility).State == EState::Passed);

		const TStrongObjectPtr<USkeletalMesh> UnrelatedMesh(NewObject<USkeletalMesh>());
		FPropertyChangedEvent PropertyChanged(nullptr);
		FCoreUObjectDelegates::OnObjectPropertyChanged.Broadcast(UnrelatedMesh.Get(), PropertyChanged);
		TestFalse(TEXT("Unrelated edits do not queue current character validation"), Dialog->bValidationRefreshQueued);
		Rig->GetSupportedEventNames().Reset();
		Rig->GetSupportedEventNames().Add(FRigUnit_BeginExecution::EventName);
		FCoreUObjectDelegates::OnObjectPropertyChanged.Broadcast(Rig, PropertyChanged);
		TestFalse(TEXT("Rig-only edits preserve the retargeter cache"), Dialog->bRetargetCacheInvalidationQueued);
		TestTrue(TEXT("Editing the selected rig immediately restarts its checks"), Dialog->GetCharacterValidationResult(ECheck::BackwardsSolve).State == EState::Checking);
		FinishValidation();
		TestTrue(TEXT("Missing Backwards Solve fails independently"), Dialog->GetCharacterValidationResult(ECheck::BackwardsSolve).State == EState::Failed);
		TestTrue(TEXT("Matching hierarchy still passes when Backwards Solve is missing"), Dialog->GetCharacterValidationResult(ECheck::RigCompatibility).State == EState::Passed);

		Rig->GetSupportedEventNames().Reset();
		Rig->GetSupportedEventNames().Add(FRigUnit_InverseExecution::EventName);
		Controller->SetParent(FRigElementKey("Joint2", ERigElementType::Bone), FRigElementKey("Joint0", ERigElementType::Bone));
		FCoreUObjectDelegates::OnObjectPropertyChanged.Broadcast(Rig, PropertyChanged);
		FinishValidation();
		TestTrue(TEXT("Backwards Solve passes with an incompatible hierarchy"), Dialog->GetCharacterValidationResult(ECheck::BackwardsSolve).State == EState::Passed);
		TestTrue(TEXT("Mismatched parent chains fail compatibility"), Dialog->GetCharacterValidationResult(ECheck::RigCompatibility).State == EState::Failed);
		Controller->SetParent(FRigElementKey("Joint2", ERigElementType::Bone), FRigElementKey("Joint1", ERigElementType::Bone));
		FCoreUObjectDelegates::OnObjectPropertyChanged.Broadcast(Rig, PropertyChanged);
		FinishValidation();
		TestTrue(TEXT("Corrected rig edits recover the previous failed compatibility result"), Dialog->GetCharacterValidationResult(ECheck::RigCompatibility).State == EState::Passed);

		Rig->GetSupportedEventNames().Reset();
		FCoreUObjectDelegates::OnObjectPropertyChanged.Broadcast(Rig, PropertyChanged);
		FinishValidation();
		TestTrue(TEXT("Unavailable rig events show unverified"), Dialog->GetCharacterValidationResult(ECheck::BackwardsSolve).State == EState::Unverified);
		Dialog->Options.RigSelection = EAnimGenOfflineRigSelection::FK;
		FinishValidation();
		TestTrue(TEXT("FK supports Backwards Solve"), Dialog->GetCharacterValidationResult(ECheck::BackwardsSolve).State == EState::Passed);
		Dialog->Options.bSetupLayeredControlRig = false;
		TestTrue(TEXT("Disabled rig checks are not applicable"), Dialog->GetCharacterValidationResult(ECheck::RigCompatibility).State == EState::NotApplicable);

		Mesh->SetSkeleton(nullptr);
		FCoreUObjectDelegates::OnObjectPropertyChanged.Broadcast(Mesh, PropertyChanged);
		TestTrue(TEXT("Mesh edits invalidate the retargeter cache"), Dialog->bRetargetCacheInvalidationQueued);
		TestTrue(TEXT("Mesh edits immediately invalidate displayed validation"), Dialog->GetCharacterValidationResult(ECheck::Skeleton).State == EState::Checking);
		FinishValidation();
		TestTrue(TEXT("Missing skeleton fails"), Dialog->GetCharacterValidationResult(ECheck::Skeleton).State == EState::Failed);
		Mesh->SetSkeleton(Skeleton);
		FCoreUObjectDelegates::OnObjectPropertyChanged.Broadcast(Mesh, PropertyChanged);
		FinishValidation();
		TestTrue(TEXT("Restoring the skeleton recovers validation"), Dialog->GetCharacterValidationResult(ECheck::Skeleton).State == EState::Passed);
		Dialog->Options.SkeletalMeshPath.Reset();
		TestTrue(TEXT("Clearing the mesh fails mesh validation immediately"), Dialog->GetCharacterValidationResult(ECheck::SkeletalMesh).State == EState::Failed);
		Dialog->StopCharacterValidation();
		FPreviewScene PreviewScene;
		UWorld* World = PreviewScene.GetWorld();
		AActor* ParentActor = World ? World->SpawnActor<AActor>() : nullptr;
		if (!World || !ParentActor)
		{
			AddError(TEXT("Child actor validation requires a preview world and parent actor."));
			return false;
		}
		UChildActorComponent* ChildActorComponent = NewObject<UChildActorComponent>(ParentActor);
		ParentActor->AddInstanceComponent(ChildActorComponent);
		ParentActor->SetRootComponent(ChildActorComponent);
		ChildActorComponent->SetChildActorClass(ASkeletalMeshActor::StaticClass());
		ChildActorComponent->RegisterComponent();
		ASkeletalMeshActor* ChildActor = Cast<ASkeletalMeshActor>(ChildActorComponent->GetChildActor());
		if (!ChildActor)
		{
			AddError(TEXT("Child actor validation requires a spawned child actor."));
			return false;
		}
		USkeletalMeshComponent* ChildMesh = ChildActor->GetSkeletalMeshComponent();
		if (!ChildMesh)
		{
			AddError(TEXT("Child actor validation requires a skeletal mesh component."));
			return false;
		}
		ChildMesh->SetSkeletalMeshAsset(Mesh);
		Dialog->Options.PreparedCharacter = MakeShared<FAnimGenOfflinePreparedCharacter>();
		FAnimGenOfflineCharacterSettings ChildActorSettings;
		ChildActorSettings.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
		ChildActorSettings.ActorClassPath = FSoftClassPath(AActor::StaticClass());
		if (!Dialog->Options.PreparedCharacter->PrepareExisting(*ParentActor, ChildActorSettings))
		{
			AddError(TEXT("Child actor validation requires the existing parent actor to be prepared."));
			return false;
		}
		TestTrue(TEXT("Child actor meshes belong to the observed character source"), Dialog->IsCharacterSourceObject(ChildMesh));
		Dialog->QueueCharacterValidationRefresh(ChildMesh);
		TestTrue(TEXT("Child actor mesh edits queue animation target rediscovery"), Dialog->bValidationSourceRefreshQueued);
		Dialog->Options.PreparedCharacter.Reset();
		return true;
	}

}

#endif
