// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/RigMapperAuthoringSetupResolver.h"
#include "CrossRig/RigMapperPoseAuthoringDriver.h"
#include "CrossRig/RigMapperPoseAuthoringTypes.h"
#include "CrossRig/RigMapperPoseAuthoringViewModel.h"
#include "CrossRig/RigMapperPreviewScene.h"
#include "CrossRig/RigMapperPreviewViewModel.h"
#include "RigMapperEditorGraphUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/DebugSkelMeshComponent.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/FileManager.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraph.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/PackagePath.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "UObject/Linker.h"
#include "UObject/Package.h"
#include "UObject/UObjectHash.h"
#include "UObject/UObjectIterator.h"

#include <limits>

namespace UE::RigMapper::PoseAuthoring::AssetTests
{
	/** Never reset or consume the interactive editor's transaction history. */
	struct FPrivateUndoBuffer
	{
		UTransactor* Previous;
		UTransBuffer* Buffer;
		FPrivateUndoBuffer()
			: Previous(GEditor->Trans)
			, Buffer(NewObject<UTransBuffer>())
		{
			Buffer->Initialize(4 * 1024 * 1024);
			GEditor->Trans = Buffer;
		}
		~FPrivateUndoBuffer()
		{
			GEditor->Trans = Previous;
		}
	};

	static double PoseDifference(const TArray<FTransform>& Left, const TArray<FTransform>& Right)
	{
		if (Left.Num() != Right.Num())
		{
			return MAX_dbl;
		}
		double Difference = 0.0;
		for (int32 Index = 0; Index < Left.Num(); ++Index)
		{
			Difference = FMath::Max(Difference, FVector::Distance(Left[Index].GetLocation(), Right[Index].GetLocation()));
			Difference = FMath::Max(Difference, Left[Index].GetRotation().AngularDistance(Right[Index].GetRotation()));
		}
		return Difference;
	}

	static TArray<TPair<TWeakObjectPtr<UDebugSkelMeshComponent>, TArray<FTransform>>> SnapshotPreviewComponentPoses(
		const FRigMapperPoseAuthoringViewModel& InSession)
	{
		TArray<TPair<TWeakObjectPtr<UDebugSkelMeshComponent>, TArray<FTransform>>> Poses;
		UWorld* PreviewWorld = InSession.GetScene()->GetWorld();
		for (TObjectIterator<UDebugSkelMeshComponent> It; It; ++It)
		{
			UDebugSkelMeshComponent* Component = *It;
			if (Component && Component->GetWorld() == PreviewWorld)
			{
				Poses.Emplace(Component, Component->GetComponentSpaceTransforms());
			}
		}
		return Poses;
	}

	static TSet<FName> SnapshotLoadedPackageNames()
	{
		TSet<FName> Names;
		for (TObjectIterator<UPackage> It; It; ++It)
		{
			Names.Add(It->GetFName());
		}
		return Names;
	}

	/**
	 * Unloads only packages this test loaded from InDirectory: anything loaded before the test (open
	 * maps, assets in editors) and anything dirty is left alone. Returns the names of test-loaded
	 * packages that are still in memory afterwards, so the caller can report the contamination.
	 */
	static TArray<FString> UnloadPackagesLoadedDuringTest(const FString& InDirectory, const TSet<FName>& InPreExisting)
	{
		TArray<FString> Survivors;
		TArray<UPackage*> Packages;
		for (TObjectIterator<UPackage> It; It; ++It)
		{
			UPackage* Package = *It;
			if (!Package || Package->HasAnyFlags(RF_ClassDefaultObject) || Package == GetTransientPackage()
				|| InPreExisting.Contains(Package->GetFName()))
			{
				continue;
			}
			const FString Loaded = FPaths::ConvertRelativePathToFull(Package->GetLoadedPath().GetLocalFullPath());
			if (Loaded.IsEmpty() || !FPaths::IsUnderDirectory(Loaded, InDirectory))
			{
				continue;
			}
			if (Package->IsDirty())
			{
				Survivors.Add(Package->GetName() + TEXT(" (dirty, kept)"));
				continue;
			}
			Packages.Add(Package);
		}
		if (Packages.IsEmpty())
		{
			return Survivors;
		}
		TArray<TWeakObjectPtr<UPackage>> Watched;
		for (UPackage* Package : Packages)
		{
			Watched.Add(Package);
			ResetLoaders(Package);
			ForEachObjectWithPackage(Package, [](UObject* Object)
			{
				Object->ClearFlags(RF_Standalone);
				return true;
			}, EGetObjectsFlags::IncludeNestedObjects);
			Package->ClearFlags(RF_Standalone);
		}
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, true);
		for (const TWeakObjectPtr<UPackage>& Package : Watched)
		{
			if (Package.IsValid())
			{
				Survivors.Add(Package->GetName());
			}
		}
		return Survivors;
	}
}

/** Explicit opt-in: this requires Beehive content and its deformation plugins, not only RigMapper. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperPoseAuthoringAssetDeformationTest,
	"RigMapper.CrossRig.PoseAuthoring.AssetDeformation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperPoseAuthoringAssetDeformationTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::PoseAuthoring::AssetTests;
	FString ContentDirectory;
	if (!FParse::Value(FCommandLine::Get(), TEXT("RigMapperTestContent="), ContentDirectory))
	{
		// The test content is opt-in, so running without it is a normal configuration rather than a problem.
		AddInfo(TEXT("SKIPPED asset-backed deformation test: provide -RigMapperTestContent=<Beehive/Content> with deformation plugins enabled."));
		return true;
	}
	ContentDirectory = FPaths::ConvertRelativePathToFull(ContentDirectory);
	ContentDirectory /= TEXT("");
	if (!ContentDirectory.EndsWith(TEXT("/")))
	{
		ContentDirectory += TEXT("/");
	}
	// The test assets are saved under /Game/Characters/... . A unique mount root would not resolve those
	// hardcoded paths. This test is opt-in via -RigMapperTestContent. UnRegisterMountPoint restores
	// the mapping but does not unload packages, so drop what this test loaded from the folder first.
	const TSet<FName> PreExistingPackages = SnapshotLoadedPackageNames();
	FPackageName::RegisterMountPoint(TEXT("/Game/"), ContentDirectory);
	ON_SCOPE_EXIT
	{
		const TArray<FString> Survivors = UnloadPackagesLoadedDuringTest(ContentDirectory, PreExistingPackages);
		if (!Survivors.IsEmpty())
		{
			AddWarning(FString::Printf(TEXT("%d test-loaded /Game package(s) remain in memory after unmount; restart the editor "
				"before using project /Game assets: %s"), Survivors.Num(), *FString::Join(Survivors, TEXT(", "))));
		}
		FPackageName::UnRegisterMountPoint(TEXT("/Game/"), ContentDirectory);
	};

	const FString RigFolder = TEXT("/Game/Characters/Player/Common/Fortnite_Base_Head/Facials/ControlRigs/");
	const FString LegacyFolder = TEXT("/Game/Characters/Player/Male/Medium/Heads/M_MED_CAU_Jonesy_Head_01/Meshes/");
	const FString ModernFolder = TEXT("/Game/Characters/Player/Male/Medium/Heads/M_MED_Jonesy3L_Head/Meshes/");
	FRigMapperAuthoringRigSettings Settings[2];
	Settings[0].Mesh = FSoftObjectPath(LegacyFolder + TEXT("M_MED_CAU_Jonesy_Head_01.M_MED_CAU_Jonesy_Head_01"));
	Settings[0].PoseAsset = FSoftObjectPath(LegacyFolder
		+ TEXT("M_MED_CAU_Jonesy_Head_01_Facial_Pose_Export_PoseAsset.M_MED_CAU_Jonesy_Head_01_Facial_Pose_Export_PoseAsset"));
	Settings[0].ControlRig = FSoftObjectPath(RigFolder + TEXT("Fortnite_Legacy_Face_CtrlRig.Fortnite_Legacy_Face_CtrlRig"));
	Settings[1].Mesh = FSoftObjectPath(ModernFolder + TEXT("M_MED_Jonesy3L_Head.M_MED_Jonesy3L_Head"));
	Settings[1].ControlRig = FSoftObjectPath(RigFolder + TEXT("Fortnite_3L_Face_CtrlRig.Fortnite_3L_Face_CtrlRig"));
	// The mesh-defaults cache is keyed by path and outlives this temporary /Game mount; runs before the unmount above.
	ON_SCOPE_EXIT
	{
		UE::RigMapper::PoseAuthoring::InvalidateMeshDefaults(Settings[0].Mesh);
		UE::RigMapper::PoseAuthoring::InvalidateMeshDefaults(Settings[1].Mesh);
	};
	// The wizard fills in the mesh's own post-process AnimBlueprint; an empty field now runs none.
	// Drop any entry cached for this path before the remount, then read the mesh just loaded. Both
	// checks are non-fatal so the Legacy rig is still exercised; they name the cause of a later
	// 3Lateral deformation failure.
	UE::RigMapper::PoseAuthoring::InvalidateMeshDefaults(Settings[1].Mesh);
	if (TestNotNull(TEXT("3Lateral mesh loads from the test content"), Cast<USkeletalMesh>(Settings[1].Mesh.TryLoad())))
	{
		Settings[1].PostProcessAnimBlueprint =
			UE::RigMapper::PoseAuthoring::DiscoverMeshDefaults(Settings[1].Mesh).PostProcessAnimBlueprint;
		TestFalse(TEXT("3Lateral mesh has a post-process AnimBlueprint (its RigLogic deformation runs there)"),
			Settings[1].PostProcessAnimBlueprint.IsNull());
	}

	FRigMapperPoseAuthoringScene Scene;
	Scene.SetActive(false);
	for (int32 RigIndex = 0; RigIndex < 2; ++RigIndex)
	{
		for (const ERigMapperAuthoringProvider Provider : {ERigMapperAuthoringProvider::RawCurves, ERigMapperAuthoringProvider::ControlCurves})
		{
			Settings[RigIndex].Provider = Provider;
			const FString Context = FString::Printf(TEXT("%s %s"), RigIndex == 0 ? TEXT("Legacy") : TEXT("3Lateral"),
				Provider == ERigMapperAuthoringProvider::RawCurves ? TEXT("raw") : TEXT("controls"));
			FRigMapperPoseAuthoringDriver Driver;
			FRigMapperAuthoringSide Side;
			FString Error;
			// Initialize fills Error; calling it inside the TestTrue message would read Error
			// before the call's other argument (the message) is guaranteed to have been evaluated.
			const bool bInitialized = Driver.Initialize(Scene, Settings[RigIndex], Side, Error);
			if (!TestTrue(Context + TEXT(" initialize: ") + Error, bInitialized))
			{
				AddError(Context + TEXT(": ") + Error);
				continue;
			}
			const TArray<FTransform> Neutral = Driver.GetComponent()->GetComponentSpaceTransforms();
			TestTrue(Context + TEXT(" has evaluated bones"), Neutral.Num() > 1);
			bool bFoundDrive = false;
			for (int32 ChannelIndex = 0; ChannelIndex < Side.Channels.Num(); ++ChannelIndex)
			{
				const FRigMapperAuthoringChannel& Channel = Side.Channels[ChannelIndex];
				if (!Channel.Name.Contains(TEXT("jaw"), ESearchCase::IgnoreCase)
					&& !Channel.Name.Contains(TEXT("brow"), ESearchCase::IgnoreCase))
				{
					continue;
				}
				FRigMapperAuthoringSide Posed = Side;
				FRigMapperAuthoringChannel& PosedChannel = Posed.Channels[ChannelIndex];
				PosedChannel.Value = Channel.SliderMin + (Channel.SliderMax - Channel.SliderMin) * 0.7;
				if (!Driver.ApplyPose(Posed, Error))
				{
					continue;
				}
				const TArray<FTransform> First = Driver.GetComponent()->GetComponentSpaceTransforms();
				const double Difference = PoseDifference(Neutral, First);
				if (Difference > 1.e-5 && Difference < MAX_dbl)
				{
					bFoundDrive = true;
					AddInfo(FString::Printf(TEXT("%s: %s=%.6g changes bones by %.6g"), *Context, *Channel.Name,
						PosedChannel.Value, Difference));
					TestTrue(Context + TEXT(" repeated pose applies"), Driver.ApplyPose(Posed, Error));
					TestTrue(Context + TEXT(" repeated pose is stable"),
						PoseDifference(First, Driver.GetComponent()->GetComponentSpaceTransforms()) < 1.e-4);
					TestTrue(Context + TEXT(" neutral applies"), Driver.ApplyPose(Side, Error));
					TestTrue(Context + TEXT(" neutral is restored"),
						PoseDifference(Neutral, Driver.GetComponent()->GetComponentSpaceTransforms()) < 1.e-4);
					break;
				}
				TestTrue(Context + TEXT(" restoring the unposed side applies"), Driver.ApplyPose(Side, Error));
			}
			TestTrue(Context + TEXT(" a facial channel produces bone deformation"), bFoundDrive);
		}
	}

	// Exercise the same session API used by the wizard, including independent reference posing and graph emission.
	URigMapperDefinition* Definition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	URigMapperDefinitionEditorGraph* Graph = NewObject<URigMapperDefinitionEditorGraph>(Definition, NAME_None, RF_Transactional);
	Graph->Initialize(Definition);
	Graph->RebuildGraph();
	TUniquePtr<FPrivateUndoBuffer> SharedMeshTransactions;
	if (GEditor && !GEditor->IsTransactionActive())
	{
		SharedMeshTransactions = MakeUnique<FPrivateUndoBuffer>();
	}
	else
	{
		AddWarning(TEXT("Shared mesh transaction assertions will be skipped: an idle editor is required."));
	}
	Settings[0].Provider = ERigMapperAuthoringProvider::RawCurves;
	Settings[1].Provider = ERigMapperAuthoringProvider::RawCurves;
	Settings[0].ControlRig.Reset();
	Settings[1].ControlRig.Reset();
	Definition->SourceSkeletalMesh = Settings[0].Mesh;
	Definition->TargetSkeletalMesh = Settings[1].Mesh;
	const bool bDefinitionPackageWasDirty = Definition->GetOutermost()->IsDirty();
	FRigMapperPoseAuthoringViewModel Session(Graph);
	Session.SetActive(false);
	TestEqual(TEXT("A new session seeds its source draft from the saved mesh"),
		Session.GetDraft(true).Mesh, Settings[0].Mesh);
	TestEqual(TEXT("A new session seeds its target draft from the saved mesh"),
		Session.GetDraft(false).Mesh, Settings[1].Mesh);
	TestFalse(TEXT("Seeding saved mesh selections does not dirty a new session"), Session.IsDirty());
	TestEqual(TEXT("Seeding saved mesh selections does not dirty the definition package"),
		Definition->GetOutermost()->IsDirty(), bDefinitionPackageWasDirty);
	TestEqual(TEXT("Initial target draft adopts the mesh post-process default"),
		Session.GetDraft(false).PostProcessAnimBlueprint,
		UE::RigMapper::PoseAuthoring::DiscoverMeshDefaults(Settings[1].Mesh).PostProcessAnimBlueprint);
	// Make saved references disagree with the requested pair so Configure must publish both selected meshes.
	if (SharedMeshTransactions)
	{
		Definition->SourceSkeletalMesh = Settings[1].Mesh;
		Definition->TargetSkeletalMesh = Settings[0].Mesh;
	}
	FRigMapperAuthoringRigSettings InvalidSetup = Settings[0];
	InvalidSetup.Mesh = FSoftObjectPath(TEXT("/RigMapperTests/MissingMesh.MissingMesh"));
	TestFalse(TEXT("Configure rejects a missing source mesh"), Session.Configure(InvalidSetup, Settings[1]));
	TestEqual(TEXT("Failed Configure does not publish a source mesh"),
		Definition->SourceSkeletalMesh.ToSoftObjectPath(), SharedMeshTransactions ? Settings[1].Mesh : Settings[0].Mesh);
	TestEqual(TEXT("Failed Configure does not publish a target mesh"),
		Definition->TargetSkeletalMesh.ToSoftObjectPath(), SharedMeshTransactions ? Settings[0].Mesh : Settings[1].Mesh);
	TestEqual(TEXT("Failed Configure leaves the source setup draft unchanged"), Session.GetDraft(true).Mesh, Settings[0].Mesh);
	TestEqual(TEXT("Failed Configure leaves the target setup draft unchanged"), Session.GetDraft(false).Mesh, Settings[1].Mesh);
	if (!TestTrue(TEXT("Wizard configures both isolated rigs"), Session.Configure(Settings[0], Settings[1])))
	{
		AddError(Session.GetStatus());
		return false;
	}
	const FBox PairBounds = Session.GetPreviewBounds();
	TestTrue(TEXT("Two displayed rigs are centered horizontally"), FMath::IsNearlyZero(PairBounds.GetCenter().X, 1.e-5));
	TestTrue(TEXT("Visible mesh bottoms are aligned rather than skeleton origins"), FMath::IsNearlyZero(PairBounds.Min.Z, 1.e-5));
	USkeletalMesh* SourceMesh = Cast<USkeletalMesh>(Settings[0].Mesh.ResolveObject());
	USkeletalMesh* TargetMesh = Cast<USkeletalMesh>(Settings[1].Mesh.ResolveObject());
	if (TestNotNull(TEXT("Configured source mesh is loaded"), SourceMesh)
		&& TestNotNull(TEXT("Configured target mesh is loaded"), TargetMesh))
	{
		const FVector SourceSize = SourceMesh->GetImportedBounds().BoxExtent * 2.0;
		const FVector TargetSize = TargetMesh->GetImportedBounds().BoxExtent * 2.0;
		const double Gap = FMath::Max(FMath::Max(SourceSize.X, TargetSize.X) * 0.15, 0.1);
		TestTrue(TEXT("Rig spacing uses visible widths, not full-body sphere radii"),
			FMath::IsNearlyEqual(PairBounds.GetSize().X, SourceSize.X + TargetSize.X + Gap, 1.e-4));
		TestTrue(TEXT("Framing height excludes skeleton-origin padding"),
			FMath::IsNearlyEqual(PairBounds.GetSize().Z, FMath::Max(SourceSize.Z, TargetSize.Z), 1.e-4));
	}
	TSharedRef<FRigMapperPreviewScene> PreviewScene =
		MakeShared<FRigMapperPreviewScene>(FPreviewScene::ConstructionValues());
	TSharedRef<FRigMapperPreviewViewModel> Preview = MakeShared<FRigMapperPreviewViewModel>();
	Preview->Initialize(PreviewScene);
	Preview->SetGraph(Graph);
	TestTrue(TEXT("Preview reports an empty mapping as invalid without creating a runtime processor"),
		Preview->GetSetupWarning().Contains(TEXT("does not currently validate")));
	TestEqual(TEXT("Preview graph setup seeds the saved source mesh path"), Preview->GetSourceMeshPath(), Settings[0].Mesh.ToString());
	TestEqual(TEXT("Preview graph setup seeds the saved target mesh path"), Preview->GetTargetMeshPath(), Settings[1].Mesh.ToString());
	TestEqual(TEXT("Preview resolves the saved source mesh"), Preview->GetSourceMesh(), SourceMesh);
	TestEqual(TEXT("Preview resolves the saved target mesh"), Preview->GetTargetMesh(), TargetMesh);
	TestEqual(TEXT("Successful Configure publishes its selected source mesh"),
		Definition->SourceSkeletalMesh.ToSoftObjectPath(), Settings[0].Mesh);
	TestEqual(TEXT("Successful Configure publishes its selected target mesh"),
		Definition->TargetSkeletalMesh.ToSoftObjectPath(), Settings[1].Mesh);

	FRigMapperPoseAuthoringViewModel Observer(Graph);
	Observer.SetActive(false);
	TestEqual(TEXT("A second session adopts the published source mesh"), Observer.GetDraft(true).Mesh, Settings[0].Mesh);
	TestFalse(TEXT("Adopting shared meshes does not dirty another session"), Observer.IsDirty());
	if (SharedMeshTransactions)
	{
		const FSoftObjectPath ExplicitPostProcess(TEXT("/RigMapperTests/ExplicitPostProcess.ExplicitPostProcess"));
		const FSoftObjectPath ExplicitPoseAsset(TEXT("/RigMapperTests/ExplicitPoseAsset.ExplicitPoseAsset"));
		{
			TStrongObjectPtr<USkeletalMesh> MeshWithoutPostProcess(NewObject<USkeletalMesh>((UObject*)GetTransientPackage()));
			URigMapperDefinition* DefaultsDefinition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage());
			URigMapperDefinitionEditorGraph* DefaultsGraph = NewObject<URigMapperDefinitionEditorGraph>(DefaultsDefinition);
			DefaultsGraph->Initialize(DefaultsDefinition);
			FRigMapperPoseAuthoringViewModel DefaultsSession(DefaultsGraph);
			DefaultsSession.SetActive(false);
			DefaultsSession.SetDraftMesh(true, Settings[1].Mesh);
			DefaultsSession.SetDraftPostProcessAnimBlueprint(true, ExplicitPostProcess);
			DefaultsSession.SetDraftMesh(true, FSoftObjectPath(MeshWithoutPostProcess.Get()));
			TestTrue(TEXT("Selecting a mesh without a post-process AnimBlueprint clears the previous picker"),
				DefaultsSession.GetDraft(true).PostProcessAnimBlueprint.IsNull());
		}
		Observer.SetDraftPostProcessAnimBlueprint(true, ExplicitPostProcess);
		Observer.SetDraftPoseAsset(true, ExplicitPoseAsset);
		const uint64 DraftRevisionBeforeSameMesh = Observer.GetDraftRevision();
		Definition->OnPreviewMeshesChanged.Broadcast();
		Observer.SetDraftMesh(true, Settings[0].Mesh);
		TestEqual(TEXT("A same-mesh notification preserves an explicit post-process pick"),
			Observer.GetDraft(true).PostProcessAnimBlueprint, ExplicitPostProcess);
		TestEqual(TEXT("A same-mesh notification preserves an explicit PoseAsset pick"),
			Observer.GetDraft(true).PoseAsset, ExplicitPoseAsset);
		TestEqual(TEXT("A same-mesh selection is a draft no-op"), Observer.GetDraftRevision(), DraftRevisionBeforeSameMesh);

		Observer.SetDraftMesh(true, Settings[1].Mesh);
		const FSoftObjectPath TargetMeshPostProcess =
			UE::RigMapper::PoseAuthoring::DiscoverMeshDefaults(Settings[1].Mesh).PostProcessAnimBlueprint;
		const FSoftObjectPath TargetMeshPoseAsset = TargetMeshPostProcess.IsNull()
			? UE::RigMapper::PoseAuthoring::DiscoverMeshDefaults(Settings[1].Mesh).PoseAsset
			: FSoftObjectPath();
		TestEqual(TEXT("Changing mesh selects the new mesh's post-process default"),
			Observer.GetDraft(true).PostProcessAnimBlueprint, TargetMeshPostProcess);
		TestEqual(TEXT("Changing mesh does not retain the previous PoseAsset override"),
			Observer.GetDraft(true).PoseAsset, TargetMeshPoseAsset);
		TestEqual(TEXT("The initiating session synchronizes the shared source draft"),
			Session.GetDraft(true).Mesh, Settings[1].Mesh);
		TestEqual(TEXT("The observing session synchronizes its source draft"),
			Observer.GetDraft(true).Mesh, Settings[1].Mesh);
		TestEqual(TEXT("Pose draft changes synchronize the preview source path"),
			Preview->GetSourceMeshPath(), Settings[1].Mesh.ToString());
		TestEqual(TEXT("Pose draft changes resolve the preview source mesh"), Preview->GetSourceMesh(), TargetMesh);
		TestEqual(TEXT("Changing a setup draft does not replace the configured source rig"),
			Session.GetSide(true).Settings.Mesh, Settings[0].Mesh);
		TestEqual(TEXT("Changing a setup draft does not replace the configured target rig"),
			Session.GetSide(false).Settings.Mesh, Settings[1].Mesh);

		const FSoftObjectPath SourceMeshPostProcess =
			UE::RigMapper::PoseAuthoring::DiscoverMeshDefaults(Settings[0].Mesh).PostProcessAnimBlueprint;
		Observer.SetDraftMesh(true, Settings[0].Mesh);
		TestEqual(TEXT("Changing back restores the source mesh's post-process default"),
			Observer.GetDraft(true).PostProcessAnimBlueprint, SourceMeshPostProcess);
		const FSoftObjectPath SourceMeshPoseAsset = SourceMeshPostProcess.IsNull()
			? UE::RigMapper::PoseAuthoring::DiscoverMeshDefaults(Settings[0].Mesh).PoseAsset
			: FSoftObjectPath();
		TestEqual(TEXT("Changing back refreshes the source mesh's PoseAsset default"),
			Observer.GetDraft(true).PoseAsset, SourceMeshPoseAsset);
		TestEqual(TEXT("Draft mesh changes publish to the shared definition"),
			Definition->SourceSkeletalMesh.ToSoftObjectPath(), Settings[0].Mesh);
		TestEqual(TEXT("The preview follows the restored source draft"), Preview->GetSourceMesh(), SourceMesh);

		Preview->SetTargetMesh(SourceMesh);
		TestEqual(TEXT("The preview target setter publishes the selected path"),
			Definition->TargetSkeletalMesh.ToSoftObjectPath(), Settings[0].Mesh);
		TestEqual(TEXT("The preview target setter synchronizes the pose draft"), Session.GetDraft(false).Mesh, Settings[0].Mesh);
		TestEqual(TEXT("Preview setters do not replace the configured target rig"),
			Session.GetSide(false).Settings.Mesh, Settings[1].Mesh);
		Preview->SetTargetMesh(TargetMesh);
		TestEqual(TEXT("Restoring the target preview restores the target draft"), Session.GetDraft(false).Mesh, Settings[1].Mesh);

		const FSoftObjectPath UnresolvedPreviewPath(TEXT("/RigMapperTests/PendingPreviewMesh.PendingPreviewMesh"));
		Preview->SetSourceMeshPath(UnresolvedPreviewPath);
		TestEqual(TEXT("Preview retains a pending source mesh path"), Preview->GetSourceMeshPath(), UnresolvedPreviewPath.ToString());
		TestNull(TEXT("An unresolved preview path has no raw loaded mesh"), Preview->GetSourceMesh());
		Preview->SetSourceMesh(SourceMesh);
		TestEqual(TEXT("A later loaded source mesh replaces the pending path"), Preview->GetSourceMesh(), SourceMesh);
		const FString PersistedSourcePathBeforeRetry = Preview->GetSourceMeshPath();
		const bool bPackageDirtyBeforeRetry = Definition->GetOutermost()->IsDirty();
		UDebugSkelMeshComponent* PreviewSourceComponent = Preview->GetSourceComponent();
		if (TestNotNull(TEXT("The source preview component is initialized for retry"), PreviewSourceComponent))
		{
			PreviewSourceComponent->SetSkeletalMesh(nullptr);
			TestNull(TEXT("Clearing the preview component removes its raw source mesh"), Preview->GetSourceMesh());
			Preview->SetSourceMesh(SourceMesh);
			TestEqual(TEXT("Reselecting the same path retries source mesh resolution"), Preview->GetSourceMesh(), SourceMesh);
			TestEqual(TEXT("Retrying the same path does not change the persisted source path"),
				Preview->GetSourceMeshPath(), PersistedSourcePathBeforeRetry);
			TestEqual(TEXT("Retrying the same path does not dirty the definition package"),
				Definition->GetOutermost()->IsDirty(), bPackageDirtyBeforeRetry);
		}
		TestFalse(TEXT("Draft changes leave session authoring work clean"), Observer.IsDirty());

		// Without a definition (launcher preview) the setter must keep the same pending-path contract.
		TSharedRef<FRigMapperPreviewScene> UnboundScene =
			MakeShared<FRigMapperPreviewScene>(FPreviewScene::ConstructionValues());
		TSharedRef<FRigMapperPreviewViewModel> UnboundPreview = MakeShared<FRigMapperPreviewViewModel>();
		UnboundPreview->Initialize(UnboundScene);
		UnboundPreview->SetTargetMesh(TargetMesh);
		UnboundPreview->SetSourceMeshPath(UnresolvedPreviewPath);
		TestEqual(TEXT("An unbound preview retains a pending source mesh path"),
			UnboundPreview->GetSourceMeshPath(), UnresolvedPreviewPath.ToString());
		TestNull(TEXT("An unbound unresolved path has no loaded mesh"), UnboundPreview->GetSourceMesh());
		TestEqual(TEXT("An unbound source edit keeps the target mesh"), UnboundPreview->GetTargetMesh(), TargetMesh);
		TestEqual(TEXT("An unbound target path reports the shown mesh"),
			UnboundPreview->GetTargetMeshPath(), Settings[1].Mesh.ToString());
		UnboundPreview->SetSourceMesh(SourceMesh);
		TestEqual(TEXT("An unbound loaded mesh replaces the pending path"),
			UnboundPreview->GetSourceMeshPath(), Settings[0].Mesh.ToString());
		TestEqual(TEXT("An unbound loaded mesh resolves"), UnboundPreview->GetSourceMesh(), SourceMesh);
	}

	const FString SourceName = TEXT("L_brow_up_pose");
	const FString UnusedSourceName = TEXT("R_brow_up_pose");
	const FString TargetName = TEXT("CTRL_expressions_browDownL");
	TestFalse(TEXT("Fresh rigs start from their rest-pose neutral"), Session.HasCustomNeutral());
	TestEqual(TEXT("Guidance starts with channel selection"), Session.GetReadiness().Step, 1);
	Session.SetChannelIncluded(true, SourceName, true);
	Session.SetChannelIncluded(true, UnusedSourceName, true);
	Session.SetChannelIncluded(false, TargetName, true);
	TestTrue(TEXT("Two selected sources for one selected target allow manual blend weights"), Session.CanUseManualBlendWeights());
	Session.SetRule(ERigMapperAuthoringRule::CombinedExpression);
	TestEqual(TEXT("Eligible draft accepts manual blend weights"), Session.GetSession().Rule, ERigMapperAuthoringRule::CombinedExpression);
	Session.ExcludeChannels(true, { UnusedSourceName });
	TestFalse(TEXT("A single selected source cannot enable manual blend weights"), Session.CanUseManualBlendWeights());
	TestEqual(TEXT("Losing draft eligibility normalizes the rule to Independent"), Session.GetSession().Rule, ERigMapperAuthoringRule::Independent);
	Session.SetRule(ERigMapperAuthoringRule::CombinedExpression);
	TestEqual(TEXT("SetRule cannot bypass manual eligibility"), Session.GetSession().Rule, ERigMapperAuthoringRule::Independent);
	Session.SetChannelIncluded(true, UnusedSourceName, true);
	TestEqual(TEXT("Guidance asks to pose both rigs"), Session.GetReadiness().Step, 2);
	TestTrue(TEXT("Source slider drives independently"), Session.SetChannelValue(true, SourceName, 0.5));
	const FRigMapperAuthoringChannel* TargetBefore = Session.FindChannel(false, TargetName);
	if (TestNotNull(TEXT("Target channel exists"), TargetBefore))
	{
		TestEqual(TEXT("Source edit never overwrites desired target"), TargetBefore->Value, TargetBefore->NeutralValue);
	}
	TestTrue(TEXT("Guidance names the rig that still needs posing"), Session.GetReadiness().Message.Contains(TEXT("target rig")));
	TestTrue(TEXT("Desired target slider drives independently"), Session.SetChannelValue(false, TargetName, 0.3));
	TestEqual(TEXT("Guidance asks to add the example"), Session.GetReadiness().Step, 3);

	TestTrue(TEXT("A custom neutral can be captured before examples"), Session.SetCurrentPoseAsNeutral());
	TestTrue(TEXT("Captured neutral is reported as custom"), Session.HasCustomNeutral());
	TestTrue(TEXT("Custom neutral can be reverted"), Session.RevertNeutralToRest());
	TestFalse(TEXT("Reverted neutral matches rest"), Session.HasCustomNeutral());
	TestEqual(TEXT("Reverting keeps the current pose as a posed example candidate"), Session.GetReadiness().Step, 3);

	Session.ExcludeChannels(true, { SourceName, UnusedSourceName });
	const uint64 BeforeRejectedCapture = Session.GetRevision();
	TestFalse(TEXT("Blank-name capture still requires selected fitting evidence"), Session.AddExample(TEXT("  ")));
	TestEqual(TEXT("Rejected capture preserves revision"), Session.GetRevision(), BeforeRejectedCapture);
	TestFalse(TEXT("Rejected capture preserves the empty source selection"), Session.FindChannel(true, SourceName)->bIncluded);
	Session.SetChannelIncluded(true, SourceName, true);
	Session.SetChannelIncluded(true, UnusedSourceName, true);
	TestTrue(TEXT("Blank example name generates a default label"), Session.AddExample(TEXT("")));
	TestEqual(TEXT("First generated name is Example 1"), Session.GetSession().Examples[0].Label, FString(TEXT("Example 1")));
	Session.SetChannelIncluded(true, SourceName, true);
	Session.SetChannelIncluded(true, UnusedSourceName, true);
	Session.SetChannelIncluded(false, TargetName, true);
	TestTrue(TEXT("A colliding generated name advances to the next available number"), Session.AddExample(TEXT("  ")));
	TestEqual(TEXT("Second generated name avoids Example 1 collision"), Session.GetSession().Examples[1].Label, FString(TEXT("Example 2")));
	TestTrue(TEXT("Remove the generated-name collision fixture"), Session.RemoveExample(1));
	TestTrue(TEXT("Rename generated example for the remaining authoring assertions"), Session.RenameExample(0, TEXT("Brow example")));
	TestTrue(TEXT("Neutral source remains explicit evidence"),
		Session.GetSession().Examples[0].Source.FindValue(UnusedSourceName) != nullptr);
	TestFalse(TEXT("Capture clears source selection"), Session.FindChannel(true, SourceName)->bIncluded);
	TestFalse(TEXT("Capture clears zero-valued source selection"), Session.FindChannel(true, UnusedSourceName)->bIncluded);
	TestFalse(TEXT("Capture clears target selection"), Session.FindChannel(false, TargetName)->bIncluded);
	TestFalse(TEXT("Neutral is locked once examples exist"), Session.RevertNeutralToRest());
	TestFalse(TEXT("An unmoved source blocks review"), Session.GetReadiness().bReady);
	Session.ExcludeChannels(true, { UnusedSourceName });
	TestFalse(TEXT("Draft selection does not rewrite recorded evidence"), Session.GetReadiness().bReady);
	TestTrue(TEXT("Recall restores the example before correcting it"), Session.RestoreExample(0));
	TestTrue(TEXT("Recall selects the recorded source"), Session.FindChannel(true, SourceName)->bIncluded);
	TestTrue(TEXT("Recall selects the explicit neutral source"), Session.FindChannel(true, UnusedSourceName)->bIncluded);
	TestTrue(TEXT("Recall selects the recorded target"), Session.FindChannel(false, TargetName)->bIncluded);
	Session.ExcludeChannels(true, { UnusedSourceName });
	TestTrue(TEXT("Manual weights remain eligible after one example records multiple sources for one target"), Session.CanUseManualBlendWeights());
	Session.SetRule(ERigMapperAuthoringRule::CombinedExpression);
	TestEqual(TEXT("Manual weights can be enabled from recorded co-occurrence"),
		Session.GetSession().Rule, ERigMapperAuthoringRule::CombinedExpression);
	Session.ExcludeChannels(true, { SourceName });
	const uint64 BeforeInvalidUpdate = Session.GetRevision();
	TestFalse(TEXT("Update rejects an empty selected source set"), Session.UpdateExample(0));
	TestEqual(TEXT("Failed update leaves revision unchanged"), Session.GetRevision(), BeforeInvalidUpdate);
	TestNotNull(TEXT("Failed update preserves original fitting evidence"), Session.GetSession().Examples[0].Source.FindValue(UnusedSourceName));
	Session.SetChannelIncluded(true, SourceName, true);
	TestTrue(TEXT("Pose current source for the replacement"), Session.SetChannelValue(true, SourceName, 0.75));
	TestTrue(TEXT("Pose current target for the replacement"), Session.SetChannelValue(false, TargetName, 0.6));
	if (const FRigMapperAuthoringChannel* UnselectedSource = Session.FindChannel(true, UnusedSourceName))
	{
		FRigMapperAuthoringChannel* MutableUnselectedSource = const_cast<FRigMapperAuthoringChannel*>(UnselectedSource);
		const double SavedUnselectedValue = MutableUnselectedSource->Value;
		MutableUnselectedSource->Value = std::numeric_limits<double>::quiet_NaN();
		const uint64 BeforeInvalidReplay = Session.GetRevision();
		TestFalse(TEXT("Update rejects a non-finite value in the full replay"), Session.UpdateExample(0));
		TestEqual(TEXT("Invalid full replay leaves revision unchanged"), Session.GetRevision(), BeforeInvalidReplay);
		TestNotNull(TEXT("Invalid full replay leaves old fitting evidence untouched"),
			Session.GetSession().Examples[0].Source.FindValue(UnusedSourceName));
		MutableUnselectedSource->Value = SavedUnselectedValue;
	}
	else
	{
		AddError(TEXT("Unselected source channel exists for full-replay validation"));
	}
	TestTrue(TEXT("Update replaces the existing example in place"), Session.UpdateExample(0));
	TestEqual(TEXT("Update preserves the example position"), Session.GetSession().Examples[0].Label, FString(TEXT("Brow example")));
	TestNull(TEXT("Update replaces sparse evidence rather than merging it"), Session.GetSession().Examples[0].Source.FindValue(UnusedSourceName));
	if (const FRigMapperPoseValue* UpdatedSource = Session.GetSession().Examples[0].Source.FindValue(SourceName))
	{
		TestEqual(TEXT("Updated fitting evidence stores the new source value"), UpdatedSource->Value, static_cast<double>(0.75f));
	}
	else
	{
		AddError(TEXT("Updated fitting evidence contains the selected source"));
	}
	if (const FRigMapperPoseValue* UpdatedTarget = Session.GetSession().Examples[0].TargetReference.FindValue(TargetName))
	{
		TestEqual(TEXT("Updated fitting evidence stores the new target value"), UpdatedTarget->Value, static_cast<double>(0.6f));
	}
	else
	{
		AddError(TEXT("Updated fitting evidence contains the selected target"));
	}
	if (const FRigMapperPoseValue* ReplaySource = Session.GetSession().ExampleReplays[0].SourcePose.FindValue(SourceName))
	{
		TestEqual(TEXT("Full replay stores the new source value"), ReplaySource->Value, static_cast<double>(0.75f));
	}
	else
	{
		AddError(TEXT("Updated full replay contains the source channel"));
	}
	if (const FRigMapperPoseValue* ReplayTarget = Session.GetSession().ExampleReplays[0].TargetPose.FindValue(TargetName))
	{
		TestEqual(TEXT("Full replay stores the new target value"), ReplayTarget->Value, static_cast<double>(0.6f));
	}
	else
	{
		AddError(TEXT("Updated full replay contains the target channel"));
	}
	TestTrue(TEXT("Update replaces full replay with unselected channel values"),
		Session.GetSession().ExampleReplays[0].SourcePose.FindValue(UnusedSourceName) != nullptr);
	TestFalse(TEXT("Replacing the only multi-source evidence normalizes manual mode"),
		Session.GetSession().Rule == ERigMapperAuthoringRule::CombinedExpression);
	TestFalse(TEXT("One source for one target in the updated example is ineligible"), Session.CanUseManualBlendWeights());
	TestTrue(TEXT("Update preserves current source selection"), Session.FindChannel(true, SourceName)->bIncluded);
	TestTrue(TEXT("Update preserves current target selection"), Session.FindChannel(false, TargetName)->bIncluded);
	TestEqual(TEXT("Update replaces full replay settings with current source settings"),
		Session.GetSession().ExampleReplays[0].SourceSettings.Provider, Session.GetSide(true).Settings.Provider);
	TestTrue(TEXT("Restore source live value for later tests"), Session.SetChannelValue(true, SourceName, 0.5));
	TestTrue(TEXT("Restore target live value for later tests"), Session.SetChannelValue(false, TargetName, 0.3));
	TestTrue(TEXT("Rename rejects empty labels"), !Session.RenameExample(0, TEXT("  ")));
	TestTrue(TEXT("Rename changes the fitting example label"), Session.RenameExample(0, TEXT("Renamed brow")));
	TestEqual(TEXT("Rename updates replay label atomically"), Session.GetSession().ExampleReplays[0].Label, FString(TEXT("Renamed brow")));
	TestTrue(TEXT("Rename preserves live selections"), Session.FindChannel(true, SourceName)->bIncluded
		&& Session.FindChannel(false, TargetName)->bIncluded);
	TestTrue(TEXT("Rename back keeps subsequent authoring assertions stable"), Session.RenameExample(0, TEXT("Brow example")));
	{
		FRigMapperPoseAuthoringSession& MutableSession = const_cast<FRigMapperPoseAuthoringSession&>(Session.GetSession());
		TArray<FRigMapperPosePair> SavedExamples = MutableSession.Examples;
		FRigMapperPosePair FirstSingleSource;
		FirstSingleSource.Label = TEXT("First single-source example");
		FirstSingleSource.Source.SetValue(SourceName, 0.5);
		FirstSingleSource.TargetReference.SetValue(TargetName, 0.3);
		FRigMapperPosePair SecondDisjointSingleSource;
		SecondDisjointSingleSource.Label = TEXT("Second disjoint example");
		SecondDisjointSingleSource.Source.SetValue(UnusedSourceName, 0.5);
		SecondDisjointSingleSource.TargetReference.SetValue(TEXT("CTRL_other"), 0.3);
		MutableSession.Examples = { FirstSingleSource, SecondDisjointSingleSource };
		TestFalse(TEXT("Different targets with one candidate each do not enable manual mode"), Session.CanUseManualBlendWeights());
		// Channel names are case-sensitive: case-only variants are distinct targets and distinct sources.
		MutableSession.Examples[1].TargetReference.Reset();
		MutableSession.Examples[1].TargetReference.SetValue(TargetName.ToUpper(), 0.3);
		TestFalse(TEXT("Case-only target variants are not merged into one multi-source target"), Session.CanUseManualBlendWeights());
		MutableSession.Examples[1].TargetReference.Reset();
		MutableSession.Examples[1].TargetReference.SetValue(TargetName, 0.3);
		MutableSession.Examples[1].Source.Reset();
		MutableSession.Examples[1].Source.SetValue(SourceName.ToUpper(), 0.5);
		TestTrue(TEXT("Case-only source variants count as two candidates"), Session.CanUseManualBlendWeights());
		MutableSession.Examples[1].Source.Reset();
		MutableSession.Examples[1].Source.SetValue(UnusedSourceName, 0.5);
		MutableSession.Examples[1].TargetReference.Reset();
		MutableSession.Examples[1].TargetReference.SetValue(TargetName, 0.3);
		TestTrue(TEXT("Candidate sources union across examples for the same target"), Session.CanUseManualBlendWeights());
		Session.SetRule(ERigMapperAuthoringRule::CombinedExpression);
		TestEqual(TEXT("Recorded co-occurrence enables manual rule selection"),
			Session.GetSession().Rule, ERigMapperAuthoringRule::CombinedExpression);
		MutableSession.Examples[1].TargetReference.Reset();
		MutableSession.Examples[1].TargetReference.SetValue(TEXT("CTRL_other"), 0.3);
		TestTrue(TEXT("Removing the only multi-source target normalizes manual mode"), Session.RemoveExample(1));
		TestEqual(TEXT("Ineligible recorded data returns to Independent"),
			Session.GetSession().Rule, ERigMapperAuthoringRule::Independent);
		MutableSession.Examples = MoveTemp(SavedExamples);
	}
	TestTrue(TEXT("Recorded examples are ready with no live selections"), Session.GetReadiness().bReady);
	Session.SetChannelIncluded(true, UnusedSourceName, true);
	TestTrue(TEXT("An unrelated next-example selection does not change readiness"), Session.GetReadiness().bReady);
	const uint64 BeforeDuplicate = Session.GetRevision();
	TestFalse(TEXT("Duplicate capture is rejected"), Session.AddExample(TEXT("Brow example")));
	TestEqual(TEXT("Duplicate capture preserves revision"), Session.GetRevision(), BeforeDuplicate);
	TestTrue(TEXT("Duplicate capture preserves next-example selection"), Session.FindChannel(true, UnusedSourceName)->bIncluded);
	TestEqual(TEXT("Duplicate capture preserves examples"), Session.GetSession().Examples.Num(), 1);
	TestTrue(TEXT("New Example clears only the draft"), Session.StartNewExample());
	TestFalse(TEXT("New Example deselects the draft channel"), Session.FindChannel(true, UnusedSourceName)->bIncluded);
	TestEqual(TEXT("New Example retains the stored example"), Session.GetSession().Examples.Num(), 1);
	TestEqual(TEXT("Guidance advances to review"), Session.GetReadiness().Step, 4);
	if (!TestTrue(TEXT("Review a one-to-one proposal"), Session.BuildProposal()))
	{
		AddError(Session.GetStatus());
		return false;
	}
	Session.SetChannelIncluded(true, UnusedSourceName, true);
	TestTrue(TEXT("Selecting the next example preserves the reviewed proposal"), Session.HasProposal());
	Session.StartNewExample();
	TestTrue(TEXT("New Example preserves the reviewed proposal"), Session.HasProposal());
	if (!TestTrue(TEXT("Proposal drives a separate mapped target"), Session.CompareProposal(true)))
	{
		AddError(Session.GetStatus());
		return false;
	}
	const FBox ComparisonBounds = Session.GetPreviewBounds();
	TestTrue(TEXT("Three-rig comparison stays horizontally centered"), FMath::IsNearlyZero(ComparisonBounds.GetCenter().X, 1.e-5));
	TestTrue(TEXT("Commit is enabled after successful comparison"), Session.CanCommitProposal());
	if (!GEditor || GEditor->IsTransactionActive())
	{
		// Only the transaction-dependent block is skipped; save/load and Animation Frame run regardless.
		AddWarning(TEXT("SKIPPED the isolated commit and graph-content assertions: an idle editor is required."));
	}
	else
	{
		{
			// Unapplied graph work plus an external definition change, as with the definition editor open.
			Graph->MarkDefinitionOutOfSync();
			Definition->Inputs.Add(TEXT("ExternalInput"));
			if (TestTrue(TEXT("The fixture is a sync conflict"), Graph->HasSyncConflictWithDefinition()))
			{
				FPrivateUndoBuffer Undo;
				TestFalse(TEXT("Commit refuses a sync conflict"), Session.CommitProposal(false));
				TestTrue(TEXT("The refusal names the conflict"), Session.GetStatus().Contains(TEXT("conflict")));
				TestTrue(TEXT("A refused commit keeps the reviewed proposal"), Session.CanCommitProposal());
			}
			Definition->Inputs.Remove(TEXT("ExternalInput"));
			Graph->RecomputeDefinitionOutOfSync();
			TestFalse(TEXT("Restoring the definition clears the conflict"), Graph->HasSyncConflictWithDefinition());
		}
		const bool bStaleFixture = TestFalse(TEXT("The stale-graph fixture starts from a clean graph"), Graph->IsDefinitionOutOfSync());
		if (bStaleFixture)
		{
			// A script or JSON edit changes the definition while the graph has no unapplied edits and no editor
			// rebuilds it. Committing into that stale graph used to write it back over the external change.
			Definition->Inputs.Add(TEXT("ExternalCleanInput"));
			{
				FPrivateUndoBuffer Undo;
				TestFalse(TEXT("Commit refuses a graph that was stale against the definition"), Session.CommitProposal(false));
			}
			TestTrue(TEXT("The refusal asks for a fresh review"), Session.GetStatus().Contains(TEXT("Review")));
			TestTrue(TEXT("The refused commit brought the graph up to date"), Graph->FindFeatureNodeByName(TEXT("ExternalCleanInput")) != nullptr);
			if (!TestTrue(TEXT("Review again after the graph caught up"), Session.BuildProposal())
				|| !TestTrue(TEXT("Compare again after the graph caught up"), Session.CompareProposal(true)))
			{
				AddError(Session.GetStatus());
				return false;
			}
		}
		{
			FPrivateUndoBuffer Undo;
			TestTrue(TEXT("Commit adds graph nodes"), Session.CommitProposal(false));
		}
		TestTrue(TEXT("Retiring the mapped rig restores the original pair placement"), Session.GetPreviewBounds().Equals(PairBounds, 1.e-4));
		TestTrue(TEXT("Runtime definition remains unchanged until normal save"), Definition->Outputs.IsEmpty());
		URigMapperDefinition* Compiled = NewObject<URigMapperDefinition>();
		Graph->ApplyToDefinition(Compiled);
		TestTrue(TEXT("Graph contains authored output"), Compiled->Outputs.Contains(TargetName));
		if (bStaleFixture)
		{
			TestTrue(TEXT("Commit kept the external definition change"), Compiled->Inputs.Contains(TEXT("ExternalCleanInput")));
		}
	}
	// Simulate a legacy loaded manual rule that became ineligible after evidence was replaced.
	FRigMapperPoseAuthoringSession& ManualRuleFixture = const_cast<FRigMapperPoseAuthoringSession&>(Session.GetSession());
	ManualRuleFixture.Rule = ERigMapperAuthoringRule::CombinedExpression;
	TestTrue(TEXT("Legacy manual state can still produce a reviewed proposal"), Session.BuildProposal());
	TestTrue(TEXT("Legacy manual state can show a comparison"), Session.CompareProposal(true));
	TestTrue(TEXT("Proposal exists before eligibility transition"), Session.HasProposal());
	Session.SetChannelIncluded(true, SourceName, true);
	TestEqual(TEXT("Ineligible legacy manual state normalizes after a user selection edit"),
		Session.GetSession().Rule, ERigMapperAuthoringRule::Independent);
	TestFalse(TEXT("Rule normalization invalidates the reviewed proposal"), Session.HasProposal());
	TestFalse(TEXT("Rule normalization clears the mapped comparison"), Session.IsShowingMapped());
	const FString SessionPath = FPaths::ProjectSavedDir() / (TEXT("PoseAuthoringTest_") + FGuid::NewGuid().ToString() + TEXT(".json"));
	ON_SCOPE_EXIT
	{
		IFileManager::Get().Delete(*SessionPath);
	};
	TestTrue(TEXT("Wizard session saves"), Session.SaveSession(SessionPath));
	const int32 ConfiguredExamplesBeforeDraftChange = Session.GetSession().Examples.Num();
	Session.SetDraftMesh(true, Settings[1].Mesh);
	TestEqual(TEXT("A draft-only setup edit preserves configured examples"),
		Session.GetSession().Examples.Num(), ConfiguredExamplesBeforeDraftChange);
	TestEqual(TEXT("A setup edit publishes before session restore"),
		Definition->SourceSkeletalMesh.ToSoftObjectPath(), Settings[1].Mesh);
	TestFalse(TEXT("A failed session load does not publish setup meshes"), Session.LoadSession(SessionPath + TEXT(".missing")));
	TestEqual(TEXT("A failed load leaves the shared source mesh unchanged"),
		Definition->SourceSkeletalMesh.ToSoftObjectPath(), Settings[1].Mesh);
	TestEqual(TEXT("A failed load leaves the configured source rig unchanged"),
		Session.GetSide(true).Settings.Mesh, Settings[0].Mesh);
	TestEqual(TEXT("A failed load preserves configured examples"),
		Session.GetSession().Examples.Num(), ConfiguredExamplesBeforeDraftChange);
	TestTrue(TEXT("Change source after saving"), Session.SetChannelValue(true, SourceName, 0.8));
	TestTrue(TEXT("Wizard session loads without losing examples"), Session.LoadSession(SessionPath));
	TestEqual(TEXT("A successful session load republishes its configured source mesh"),
		Definition->SourceSkeletalMesh.ToSoftObjectPath(), Settings[0].Mesh);
	TestEqual(TEXT("A successful session load republishes its configured target mesh"),
		Definition->TargetSkeletalMesh.ToSoftObjectPath(), Settings[1].Mesh);
	TestEqual(TEXT("Session restore synchronizes the other session's source draft"), Observer.GetDraft(true).Mesh, Settings[0].Mesh);
	TestEqual(TEXT("Example retained"), Session.GetSession().Examples.Num(), 1);
	TestEqual(TEXT("Renamed example label survives session roundtrip"), Session.GetSession().Examples[0].Label, FString(TEXT("Brow example")));
	TestEqual(TEXT("Paired replay label survives session roundtrip"), Session.GetSession().ExampleReplays[0].Label, FString(TEXT("Brow example")));
	const FRigMapperAuthoringChannel* ReloadedTarget = Session.FindChannel(false, TargetName);
	if (!TestNotNull(TEXT("Reload retained the target channel"), ReloadedTarget))
	{
		return false;
	}
	TestTrue(TEXT("Reload retains native-float target value"),
		FMath::IsNearlyEqual(ReloadedTarget->Value, static_cast<double>(0.3f), 1.e-8));
	Session.SetChannelIncluded(true, UnusedSourceName, true);
	FRigMapperPoseAuthoringSession& ReplayFixture = const_cast<FRigMapperPoseAuthoringSession&>(Session.GetSession());
	TArray<FRigMapperAuthoringExampleReplay> SavedReplays = MoveTemp(ReplayFixture.ExampleReplays);
	ReplayFixture.ExampleReplays.Reset();
	const uint64 BeforeMissingReplay = Session.GetRevision();
	TestFalse(TEXT("Legacy evidence without full replay cannot recall"), Session.RestoreExample(0));
	TestEqual(TEXT("Missing replay leaves revision unchanged"), Session.GetRevision(), BeforeMissingReplay);
	TestTrue(TEXT("Missing replay leaves current selection unchanged"), Session.FindChannel(true, UnusedSourceName)->bIncluded);
	ReplayFixture.ExampleReplays = MoveTemp(SavedReplays);
	const FSoftObjectPath SourceDraftBeforeRecall = Session.GetDraft(true).Mesh;
	const FSoftObjectPath TargetDraftBeforeRecall = Session.GetDraft(false).Mesh;
	TestTrue(TEXT("Exact example replay"), Session.RestoreExample(0));
	TestEqual(TEXT("Example recall does not change the source setup draft"), Session.GetDraft(true).Mesh, SourceDraftBeforeRecall);
	TestEqual(TEXT("Example recall does not change the target setup draft"), Session.GetDraft(false).Mesh, TargetDraftBeforeRecall);
	TestTrue(TEXT("Recalled saved example restores source selection"), Session.FindChannel(true, SourceName)->bIncluded);
	TestTrue(TEXT("Recalled saved example restores target selection"), Session.FindChannel(false, TargetName)->bIncluded);
	TestFalse(TEXT("Recall removes unrelated current selections"), Session.FindChannel(true, UnusedSourceName)->bIncluded);
	TestEqual(TEXT("Recall restores updated full target pose"), Session.FindChannel(false, TargetName)->Value, static_cast<double>(0.6f));
	TestEqual(TEXT("Recall restores updated full source pose"), Session.FindChannel(true, SourceName)->Value, static_cast<double>(0.75f));
	Session.StartNewMappingGroup();
	TestFalse(TEXT("New group clears old selection"), Session.FindChannel(true, SourceName)->bIncluded);

	FRigMapperAuthoringRigSettings FrameSettings = Settings[1];
	FrameSettings.Provider = ERigMapperAuthoringProvider::AnimationFrame;
	// The wizard clears hidden fields when a provider is picked; the fixture must match that state.
	FrameSettings.ControlRig.Reset();
	FrameSettings.Animation = FSoftObjectPath(
		TEXT("/Game/Beehive/RigMapper/Test/AnimSequences/FN_3L_lipsync01.FN_3L_lipsync01"));
	FrameSettings.TimeSeconds = 0.25;
	if (!TestTrue(TEXT("Wizard configures independent animation-frame providers"), Session.Configure(FrameSettings, FrameSettings)))
	{
		AddError(Session.GetStatus());
		return false;
	}
	if (!TestTrue(TEXT("Animation exposes channels"), !Session.GetSide(true).Channels.IsEmpty()))
	{
		return false;
	}
	const FString FrameChannel = Session.GetSide(true).Channels[0].Name;
	TestFalse(TEXT("Animation frame starts unfrozen"), Session.GetSide(true).Settings.bFrozenFrame);
	TestFalse(TEXT("Target animation frame starts unfrozen"), Session.GetSide(false).Settings.bFrozenFrame);
	TestTrue(TEXT("New Group freezes animation frames before applying curve-neutral overrides"), Session.StartNewMappingGroup());
	TestTrue(TEXT("New Group leaves the source animation frame frozen"), Session.GetSide(true).Settings.bFrozenFrame);
	TestTrue(TEXT("New Group leaves the target animation frame frozen"), Session.GetSide(false).Settings.bFrozenFrame);
	TestEqual(TEXT("New Group resets the initial source animation sample to channel neutral"),
		Session.FindChannel(true, FrameChannel)->Value, Session.FindChannel(true, FrameChannel)->NeutralValue);
	TestEqual(TEXT("New Group clears source selection"), Session.FindChannel(true, FrameChannel)->bIncluded, false);
	TestEqual(TEXT("New Group clears target selection"), Session.FindChannel(false, FrameChannel)->bIncluded, false);
	TestEqual(TEXT("Empty animation group returns to channel selection guidance"), Session.GetReadiness().Step, 1);
	TestTrue(TEXT("Frozen source accepts edits"), Session.SetChannelValue(true, FrameChannel, 0.15));
	TestTrue(TEXT("Frozen target accepts edits"), Session.SetChannelValue(false, FrameChannel, 0.2));
	TestTrue(TEXT("Current frames can define a custom neutral"), Session.SetCurrentPoseAsNeutral());
	const FRigMapperPoseValue* CustomNeutralValue = Session.GetSide(true).Neutral.FindValue(FrameChannel);
	if (!TestNotNull(TEXT("Custom neutral recorded the frozen channel"), CustomNeutralValue))
	{
		return false;
	}
	const double CustomNeutral = CustomNeutralValue->Value;
	const FRigMapperPoseSnapshot CustomSourceNeutral = Session.GetSide(true).Neutral;
	const FRigMapperPoseSnapshot CustomTargetNeutral = Session.GetSide(false).Neutral;
	const FDateTime NeutralTimestamp = Session.GetSide(true).Neutral.CapturedAtUtc;
	Session.SetChannelIncluded(true, FrameChannel, true);
	Session.SetChannelIncluded(false, FrameChannel, true);
	TestTrue(TEXT("Edit away from custom neutral"), Session.SetChannelValue(true, FrameChannel, 0.35));
	TestTrue(TEXT("Record original frame plus full replay pose"), Session.AddExample(TEXT("Frame A")));
	const double OriginalTime = Session.GetSide(true).Settings.TimeSeconds;
	TestTrue(TEXT("Sample another frame"), Session.SampleAnimation(true, 0.75));
	TestTrue(TEXT("Sampling reports its own status instead of the previous action's"),
		Session.GetStatus().StartsWith(TEXT("Sampled source frame")));
	const FRigMapperPoseValue* SampledNeutral = Session.GetSide(true).Neutral.FindValue(FrameChannel);
	if (!TestNotNull(TEXT("Neutral still present after resampling"), SampledNeutral))
	{
		return false;
	}
	TestEqual(TEXT("Resampling preserves authored neutral"), SampledNeutral->Value, CustomNeutral);
	TestEqual(TEXT("Resampling preserves neutral provenance"), Session.GetSide(true).Neutral.CapturedAtUtc, NeutralTimestamp);
	{
		// Simulate a current frame that does not expose the channel the session neutral still covers, so
		// recall re-exposes it from the recorded frame with no current channel to copy NeutralValue from.
		FRigMapperPoseAuthoringSession& InventoryFixture = const_cast<FRigMapperPoseAuthoringSession&>(Session.GetSession());
		InventoryFixture.Source.Channels.RemoveAll([&FrameChannel](const FRigMapperAuthoringChannel& Channel)
		{
			return Channel.Name.Equals(FrameChannel, ESearchCase::CaseSensitive);
		});
	}
	if (!TestTrue(TEXT("Animation example recalls original frame"), Session.RestoreExample(0)))
	{
		AddError(Session.GetStatus());
		return false;
	}
	TestEqual(TEXT("Original frame time restored"), Session.GetSide(true).Settings.TimeSeconds, OriginalTime);
	const FRigMapperAuthoringChannel* RestoredFrameChannel = Session.FindChannel(true, FrameChannel);
	if (!TestNotNull(TEXT("Recalled example retained the frozen channel"), RestoredFrameChannel))
	{
		return false;
	}
	TestEqual(TEXT("Recall gives a re-exposed channel the session's custom neutral"), RestoredFrameChannel->NeutralValue, CustomNeutral);
	TestEqual(TEXT("Original edited source curve restored"), RestoredFrameChannel->Value, static_cast<double>(0.35f));
	TestEqual(TEXT("Original edited target curve restored"), Session.FindChannel(false, FrameChannel)->Value, static_cast<double>(0.2f));
	TestTrue(TEXT("Original frame source selection restored"), RestoredFrameChannel->bIncluded);
	TestTrue(TEXT("Original frame target selection restored"), Session.FindChannel(false, FrameChannel)->bIncluded);
	if (!TestTrue(TEXT("Save frozen-frame session"), Session.SaveSession(SessionPath)))
	{
		AddError(Session.GetStatus());
		return false;
	}
	if (!TestTrue(TEXT("Reload frozen-frame session"), Session.LoadSession(SessionPath)))
	{
		AddError(Session.GetStatus());
		return false;
	}
	if (!TestTrue(TEXT("Resample loaded session"), Session.SampleAnimation(true, 0.75)))
	{
		AddError(Session.GetStatus());
		return false;
	}
	const FRigMapperPoseValue* ReloadedNeutral = Session.GetSide(true).Neutral.FindValue(FrameChannel);
	if (!TestNotNull(TEXT("Loaded neutral remains present"), ReloadedNeutral))
	{
		return false;
	}
	TestEqual(TEXT("Loaded custom neutral survives sampling"), ReloadedNeutral->Value, CustomNeutral);
	TestTrue(TEXT("Loaded frozen target accepts a live pose edit"), Session.SetChannelValue(false, FrameChannel, 0.37));

	// A bad target neutral makes the second staged driver reject the reset. The failed operation must
	// leave the existing group and its source-side pose untouched before a subsequent valid reset.
	FRigMapperPoseAuthoringSession& GroupFixture = const_cast<FRigMapperPoseAuthoringSession&>(Session.GetSession());
	FRigMapperAuthoringChannel* PoisonedTargetChannel = GroupFixture.Target.Channels.FindByPredicate(
		[&FrameChannel](const FRigMapperAuthoringChannel& Channel)
		{
			return Channel.Name.Equals(FrameChannel, ESearchCase::CaseSensitive);
		});
	if (!TestNotNull(TEXT("Target animation channel exists for atomic failure injection"), PoisonedTargetChannel))
	{
		return false;
	}
	const FRigMapperPoseAuthoringSession BeforeRejectedGroup = Session.GetSession();
	const FRigMapperAuthoringChannel* BeforeRejectedSourceChannel = BeforeRejectedGroup.Source.Channels.FindByPredicate(
		[&FrameChannel](const FRigMapperAuthoringChannel& Channel)
		{
			return Channel.Name.Equals(FrameChannel, ESearchCase::CaseSensitive);
		});
	const FRigMapperAuthoringChannel* BeforeRejectedTargetChannel = BeforeRejectedGroup.Target.Channels.FindByPredicate(
		[&FrameChannel](const FRigMapperAuthoringChannel& Channel)
		{
			return Channel.Name.Equals(FrameChannel, ESearchCase::CaseSensitive);
		});
	if (!TestNotNull(TEXT("Source channel snapshot exists"), BeforeRejectedSourceChannel)
		|| !TestNotNull(TEXT("Target channel snapshot exists"), BeforeRejectedTargetChannel))
	{
		return false;
	}
	const uint64 RevisionBeforeRejectedGroup = Session.GetRevision();
	const int32 ReplaysBeforeRejectedGroup = GroupFixture.ExampleReplays.Num();
	const TArray<TPair<TWeakObjectPtr<UDebugSkelMeshComponent>, TArray<FTransform>>> PreviewPosesBeforeRejectedGroup =
		SnapshotPreviewComponentPoses(Session);
	TestTrue(TEXT("Both configured rigs have observable preview poses"), PreviewPosesBeforeRejectedGroup.Num() >= 2);
	const double ValidTargetNeutral = PoisonedTargetChannel->NeutralValue;
	PoisonedTargetChannel->NeutralValue = static_cast<double>(TNumericLimits<float>::Max()) * 2.0;
	TestFalse(TEXT("New Group rejects an unrepresentable target neutral"), Session.StartNewMappingGroup());
	TestEqual(TEXT("Rejected group reset preserves the revision"), Session.GetRevision(), RevisionBeforeRejectedGroup);
	TestEqual(TEXT("Rejected group reset preserves the current source pose value"),
		Session.FindChannel(true, FrameChannel)->Value, BeforeRejectedSourceChannel->Value);
	TestEqual(TEXT("Rejected group reset preserves the target pose value"),
		Session.FindChannel(false, FrameChannel)->Value, BeforeRejectedTargetChannel->Value);
	TestEqual(TEXT("Rejected group reset preserves source selection"),
		Session.FindChannel(true, FrameChannel)->bIncluded, BeforeRejectedSourceChannel->bIncluded);
	TestEqual(TEXT("Rejected group reset preserves target selection"),
		Session.FindChannel(false, FrameChannel)->bIncluded, BeforeRejectedTargetChannel->bIncluded);
	TestEqual(TEXT("Rejected group reset preserves recorded examples"),
		Session.GetSession().Examples.Num(), BeforeRejectedGroup.Examples.Num());
	TestEqual(TEXT("Rejected group reset preserves complete example replays"),
		GroupFixture.ExampleReplays.Num(), ReplaysBeforeRejectedGroup);
	const TArray<TPair<TWeakObjectPtr<UDebugSkelMeshComponent>, TArray<FTransform>>> PreviewPosesAfterRejectedGroup =
		SnapshotPreviewComponentPoses(Session);
	TestEqual(TEXT("Rejected group reset preserves the live preview rig count"),
		PreviewPosesAfterRejectedGroup.Num(), PreviewPosesBeforeRejectedGroup.Num());
	for (const TPair<TWeakObjectPtr<UDebugSkelMeshComponent>, TArray<FTransform>>& Pose : PreviewPosesBeforeRejectedGroup)
	{
		UDebugSkelMeshComponent* Component = Pose.Key.Get();
		if (!TestNotNull(TEXT("The original preview component survives the rejected reset"), Component))
		{
			continue;
		}
		TestTrue(TEXT("Rejected group reset leaves live preview transforms unchanged"),
			PoseDifference(Pose.Value, Component->GetComponentSpaceTransforms()) < 1.e-4);
	}
	PoisonedTargetChannel->NeutralValue = ValidTargetNeutral;

	const FRigMapperPoseValue* ExpectedTargetNeutral = CustomTargetNeutral.FindValue(FrameChannel);
	if (!TestNotNull(TEXT("Captured target custom neutral contains the animation channel"), ExpectedTargetNeutral))
	{
		return false;
	}
	const uint32 CommittedDefinitionHash = Definition->ComputeContentHash();
	const int32 CommittedGraphNodeCount = Graph->Nodes.Num();
	const FRigMapperAuthoringRigSettings DraftSourceBeforeGroup = Session.GetDraft(true);
	const FRigMapperAuthoringRigSettings DraftTargetBeforeGroup = Session.GetDraft(false);
	TestTrue(TEXT("New Group resets both animation-backed poses"), Session.StartNewMappingGroup());
	TestTrue(TEXT("New Group keeps the source frame frozen for neutral overrides"), Session.GetSide(true).Settings.bFrozenFrame);
	TestTrue(TEXT("New Group keeps the target frame frozen for neutral overrides"), Session.GetSide(false).Settings.bFrozenFrame);
	TestTrue(TEXT("New Group preserves the authored custom neutral"), Session.HasCustomNeutral());
	TestEqual(TEXT("New Group preserves custom source neutral provenance"),
		Session.GetSide(true).Neutral.CapturedAtUtc, BeforeRejectedGroup.Source.Neutral.CapturedAtUtc);
	TestEqual(TEXT("New Group preserves custom target neutral provenance"),
		Session.GetSide(false).Neutral.CapturedAtUtc, BeforeRejectedGroup.Target.Neutral.CapturedAtUtc);
	TestEqual(TEXT("New Group preserves source neutral values"), Session.GetSide(true).Neutral.Values.Num(),
		CustomSourceNeutral.Values.Num());
	TestEqual(TEXT("New Group preserves target neutral values"), Session.GetSide(false).Neutral.Values.Num(),
		CustomTargetNeutral.Values.Num());
	TestEqual(TEXT("New Group preserves source neutral provider"), Session.GetSide(true).Neutral.Provider, CustomSourceNeutral.Provider);
	TestEqual(TEXT("New Group preserves target neutral provider"), Session.GetSide(false).Neutral.Provider, CustomTargetNeutral.Provider);
	if (const FRigMapperPoseValue* PreservedSourceNeutral = Session.GetSide(true).Neutral.FindValue(FrameChannel))
	{
		TestEqual(TEXT("New Group preserves the authored source neutral value"), PreservedSourceNeutral->Value, CustomNeutral);
	}
	else
	{
		AddError(TEXT("New Group removed the authored source neutral value."));
	}
	if (const FRigMapperPoseValue* PreservedTargetNeutral = Session.GetSide(false).Neutral.FindValue(FrameChannel))
	{
		TestEqual(TEXT("New Group preserves the authored target neutral value"), PreservedTargetNeutral->Value,
			ExpectedTargetNeutral->Value);
	}
	else
	{
		AddError(TEXT("New Group removed the authored target neutral value."));
	}
	for (const bool bSource : { true, false })
	{
		const FRigMapperAuthoringSide& Side = Session.GetSide(bSource);
		for (const FRigMapperAuthoringChannel& Channel : Side.Channels)
		{
			TestEqual(FString::Printf(TEXT("New Group resets %s %s to its own neutral"),
				bSource ? TEXT("source") : TEXT("target"), *Channel.Name), Channel.Value, Channel.NeutralValue);
			TestFalse(FString::Printf(TEXT("New Group deselects %s %s"),
				bSource ? TEXT("source") : TEXT("target"), *Channel.Name), Channel.bIncluded);
		}
	}
	TestTrue(TEXT("New Group clears persisted examples"), Session.GetSession().Examples.IsEmpty());
	TestTrue(TEXT("New Group clears full-pose example replays"), GroupFixture.ExampleReplays.IsEmpty());
	TestEqual(TEXT("New Group returns to channel selection guidance"), Session.GetReadiness().Step, 1);
	TestFalse(TEXT("New Group is not ready without selected channels and examples"), Session.GetReadiness().bReady);
	TestEqual(TEXT("New Group preserves committed definition content"), Definition->ComputeContentHash(), CommittedDefinitionHash);
	TestEqual(TEXT("New Group preserves committed graph nodes"), Graph->Nodes.Num(), CommittedGraphNodeCount);
	TestEqual(TEXT("New Group preserves source setup draft mesh"), Session.GetDraft(true).Mesh.ToString(),
		DraftSourceBeforeGroup.Mesh.ToString());
	TestEqual(TEXT("New Group preserves source setup draft animation"), Session.GetDraft(true).Animation.ToString(),
		DraftSourceBeforeGroup.Animation.ToString());
	TestEqual(TEXT("New Group preserves source setup draft time"), Session.GetDraft(true).TimeSeconds, DraftSourceBeforeGroup.TimeSeconds);
	TestEqual(TEXT("New Group preserves source setup draft provider"), Session.GetDraft(true).Provider, DraftSourceBeforeGroup.Provider);
	TestEqual(TEXT("New Group preserves target setup draft mesh"), Session.GetDraft(false).Mesh.ToString(),
		DraftTargetBeforeGroup.Mesh.ToString());
	TestEqual(TEXT("New Group preserves target setup draft animation"), Session.GetDraft(false).Animation.ToString(),
		DraftTargetBeforeGroup.Animation.ToString());
	TestEqual(TEXT("New Group preserves target setup draft time"), Session.GetDraft(false).TimeSeconds, DraftTargetBeforeGroup.TimeSeconds);
	TestEqual(TEXT("New Group preserves target setup draft provider"), Session.GetDraft(false).Provider, DraftTargetBeforeGroup.Provider);
	Observer.Shutdown();
	Session.Shutdown();
	return true;
}

#endif
