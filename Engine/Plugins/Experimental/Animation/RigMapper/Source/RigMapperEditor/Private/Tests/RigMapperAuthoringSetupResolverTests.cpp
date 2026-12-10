// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/RigMapperAuthoringSetupResolver.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimInstance.h"
#include "Animation/PoseAsset.h"
#include "Animation/PreviewAssetAttachComponent.h"
#include "Animation/Skeleton.h"
#include "CrossRig/RigMapperPoseAuthoringTypes.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Misc/TransactionObjectEvent.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "UObject/GarbageCollection.h"
#include "UObject/Linker.h"
#include "UObject/Package.h"
#include "Templates/Function.h"
#include "UObject/SavePackage.h"
#include "UObject/UObjectHash.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAuthoringSetupPreflightTest,
	"RigMapper.CrossRig.PoseAuthoring.SetupPreflight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAuthoringSetupPreflightTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::PoseAuthoring;
	FRigMapperAuthoringRigSettings Settings;
	FString Error;
	TestFalse(TEXT("A missing mesh is rejected"), PreflightProvider(Settings, Error));
	TestTrue(TEXT("The missing-mesh failure names a mesh"), Error.Contains(TEXT("skeletal mesh")));

	Settings.Mesh = FSoftObjectPath(TEXT("/Game/Test/Mesh.Mesh"));
	Settings.Provider = ERigMapperAuthoringProvider::AnimationFrame;
	TestFalse(TEXT("Animation Frame without a sequence is rejected"), PreflightProvider(Settings, Error));
	TestTrue(TEXT("The sequence failure names Animation Sequence"), Error.Contains(TEXT("Animation Sequence")));

	Settings.PoseAsset = FSoftObjectPath(TEXT("/Game/Test/Pose.Pose"));
	Settings.Animation = FSoftObjectPath(TEXT("/Game/Test/Anim.Anim"));
	TestFalse(TEXT("Animation Frame plus PoseAsset is rejected"), PreflightProvider(Settings, Error));
	TestTrue(TEXT("The PoseAsset conflict names PoseAsset"), Error.Contains(TEXT("PoseAsset")));

	Settings.PoseAsset.Reset();
	TestTrue(TEXT("Animation Frame with a sequence and no PoseAsset is accepted"), PreflightProvider(Settings, Error));
	TestTrue(TEXT("A successful preflight clears a stale error"), Error.IsEmpty());

	Settings.Provider = ERigMapperAuthoringProvider::ControlCurves;
	TestFalse(TEXT("Control Curves without a Control Rig or mesh default is rejected"), PreflightProvider(Settings, Error));
	TestTrue(TEXT("The Control Curves failure names Control Rig"), Error.Contains(TEXT("Control Rig")));

	Settings.ControlRig = FSoftObjectPath(TEXT("/Game/Test/Rig.Rig"));
	TestTrue(TEXT("Control Curves with an explicit Control Rig is accepted"), PreflightProvider(Settings, Error));

	Settings.Provider = ERigMapperAuthoringProvider::RawCurves;
	Settings.PostProcessAnimBlueprint = FSoftObjectPath(TEXT("/Game/Test/Post.Post"));
	Settings.PoseAsset = FSoftObjectPath(TEXT("/Game/Test/Pose.Pose"));
	TestFalse(TEXT("PoseAsset plus post-process AnimBlueprint is rejected"), PreflightProvider(Settings, Error));
	TestTrue(TEXT("The double-deform failure names both options"), Error.Contains(TEXT("PoseAsset")) && Error.Contains(TEXT("post-process")));

	Settings.PostProcessAnimBlueprint.Reset();
	TestTrue(TEXT("Raw Curves with a PoseAsset and no post-process AnimBlueprint is accepted"), PreflightProvider(Settings, Error));

	FRigMapperAuthoringRigSettings Inherited = Settings;
	Inherited.Provider = ERigMapperAuthoringProvider::ControlCurves;
	Inherited.Mesh = FSoftObjectPath(TEXT("/Game/Test/Other.Other"));
	Inherited.ControlRig = FSoftObjectPath(TEXT("/Game/Test/OldDefault.OldDefault"));
	RefreshInheritedAssets(Inherited, FSoftObjectPath(TEXT("/Game/Missing/Mesh.Mesh")));
	TestEqual(TEXT("An explicit Control Rig survives a mesh change with no previous defaults"),
		Inherited.ControlRig.ToString(), FString(TEXT("/Game/Test/OldDefault.OldDefault")));

	Inherited.Provider = ERigMapperAuthoringProvider::RawCurves;
	RefreshInheritedAssets(Inherited, Inherited.Mesh);
	TestTrue(TEXT("Raw Curves does not keep a hidden Control Rig from mesh defaults"), Inherited.ControlRig.IsNull());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAuthoringSetupMeshDefaultsCacheTest,
	"RigMapper.CrossRig.PoseAuthoring.MeshDefaultsCache",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAuthoringSetupMeshDefaultsCacheTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::PoseAuthoring;

	// The editor binds this delegate to the user's Allow Incompatible Skeleton Selection preference, which makes every
	// skeleton compatible and would hide the incompatible-skeleton check at the end of this test.
	TGuardValue<FAreAllSkeletonsCompatible> AllSkeletonsCompatibleGuard(USkeleton::AreAllSkeletonsCompatibleDelegate, FAreAllSkeletonsCompatible());

	USkeleton* Skeleton = NewObject<USkeleton>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	USkeletalMesh* Mesh = NewObject<USkeletalMesh>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	UPoseAsset* PoseA = NewObject<UPoseAsset>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	UPoseAsset* PoseB = NewObject<UPoseAsset>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	if (!TestNotNull(TEXT("Transient skeleton"), Skeleton)
		|| !TestNotNull(TEXT("Transient mesh"), Mesh)
		|| !TestNotNull(TEXT("Transient PoseA"), PoseA)
		|| !TestNotNull(TEXT("Transient PoseB"), PoseB))
	{
		return false;
	}

	Mesh->SetSkeleton(Skeleton);
	PoseA->SetSkeleton(Skeleton);
	PoseB->SetSkeleton(Skeleton);

	FPreviewAssetAttachContainer& Attached = Mesh->GetPreviewAttachedAssetContainer();
	Attached.AddAttachedObject(PoseA, TEXT("face"));

	const FSoftObjectPath MeshPath(Mesh);
	// The cache is process-wide; never leave an entry for a transient mesh behind.
	ON_SCOPE_EXIT
	{
		InvalidateMeshDefaults(MeshPath);
	};
	const FRigMapperAuthoringMeshDefaults First = DiscoverMeshDefaults(MeshPath);
	TestEqual(TEXT("Exactly one attached PoseAsset is inherited"), First.AttachedPoseAssetCount, 1);
	TestEqual(TEXT("The inherited PoseAsset is PoseA"), First.PoseAsset.ToString(), FSoftObjectPath(PoseA).ToString());

	Attached.RemoveAttachedObject(PoseA, TEXT("face"));
	Attached.AddAttachedObject(PoseB, TEXT("face"));

	FPropertyChangedEvent PropertyEvent(nullptr);
	FCoreUObjectDelegates::OnObjectPropertyChanged.Broadcast(Mesh, PropertyEvent);

	const FRigMapperAuthoringMeshDefaults AfterSwap = DiscoverMeshDefaults(MeshPath);
	TestEqual(TEXT("Same-socket PoseAsset swap still reports one attached asset"), AfterSwap.AttachedPoseAssetCount, 1);
	TestEqual(TEXT("Property-change invalidation picks up PoseB at the same socket"), AfterSwap.PoseAsset.ToString(), FSoftObjectPath(PoseB).ToString());

	// Undo/redo restores objects without OnObjectPropertyChanged; the transaction hook must cover it.
	Attached.RemoveAttachedObject(PoseB, TEXT("face"));
	Attached.AddAttachedObject(PoseA, TEXT("face"));
	FCoreUObjectDelegates::OnObjectTransacted.Broadcast(Mesh, FTransactionObjectEvent());
	const FRigMapperAuthoringMeshDefaults AfterUndo = DiscoverMeshDefaults(MeshPath);
	TestEqual(TEXT("Transaction invalidation picks up PoseA back at the same socket"),
		AfterUndo.PoseAsset.ToString(), FSoftObjectPath(PoseA).ToString());

	// Compatibility is read from the PoseAsset's skeleton, so an edit to the PoseAsset alone must invalidate.
	USkeleton* OtherSkeleton = NewObject<USkeleton>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	PoseA->SetSkeleton(OtherSkeleton);
	FCoreUObjectDelegates::OnObjectPropertyChanged.Broadcast(PoseA, PropertyEvent);
	const FRigMapperAuthoringMeshDefaults AfterPoseEdit = DiscoverMeshDefaults(MeshPath);
	TestEqual(TEXT("A PoseAsset moved to an incompatible skeleton is no longer inherited"), AfterPoseEdit.AttachedPoseAssetCount, 0);
	TestTrue(TEXT("No PoseAsset is inherited after the incompatible edit"), AfterPoseEdit.PoseAsset.IsNull());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAuthoringSetupPostProcessAutoFillTest,
	"RigMapper.CrossRig.PoseAuthoring.PostProcessAutoFill",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAuthoringSetupPostProcessAutoFillTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::PoseAuthoring;

	USkeleton* Skeleton = NewObject<USkeleton>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	USkeletalMesh* WithPostProcess = NewObject<USkeletalMesh>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	USkeletalMesh* WithoutPostProcess = NewObject<USkeletalMesh>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	UPoseAsset* Pose = NewObject<UPoseAsset>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	if (!TestNotNull(TEXT("Transient skeleton"), Skeleton)
		|| !TestNotNull(TEXT("Transient mesh with post-process"), WithPostProcess)
		|| !TestNotNull(TEXT("Transient mesh without post-process"), WithoutPostProcess)
		|| !TestNotNull(TEXT("Transient PoseAsset"), Pose))
	{
		return false;
	}
	WithPostProcess->SetSkeleton(Skeleton);
	WithoutPostProcess->SetSkeleton(Skeleton);
	Pose->SetSkeleton(Skeleton);
	WithPostProcess->SetPostProcessAnimBlueprint(UAnimInstance::StaticClass());
	const FSoftObjectPath MeshRig(TEXT("/Game/Test/MeshRig.MeshRig"));
	WithPostProcess->SetDefaultAnimatingRig(TSoftObjectPtr<UObject>(MeshRig));
	// The mesh with a post-process also carries a PoseAsset: the post-process must win.
	WithPostProcess->GetPreviewAttachedAssetContainer().AddAttachedObject(Pose, TEXT("face"));

	const FSoftObjectPath WithPath(WithPostProcess);
	const FSoftObjectPath WithoutPath(WithoutPostProcess);
	const FSoftObjectPath MeshPostProcess(UAnimInstance::StaticClass());
	ON_SCOPE_EXIT
	{
		InvalidateMeshDefaults(WithPath);
		InvalidateMeshDefaults(WithoutPath);
	};

	FRigMapperAuthoringRigSettings Settings;
	Settings.Mesh = WithPath;
	RefreshInheritedAssets(Settings, FSoftObjectPath());
	TestEqual(TEXT("The mesh post-process AnimBlueprint is selected automatically"),
		Settings.PostProcessAnimBlueprint.ToString(), MeshPostProcess.ToString());
	TestTrue(TEXT("An attached PoseAsset is not also selected when the mesh has a post-process"), Settings.PoseAsset.IsNull());
	FString Error;
	TestTrue(TEXT("The auto-filled setup passes preflight"), PreflightProvider(Settings, Error));
	const FString Summary = DescribeDeformationSetup(Settings);
	TestTrue(TEXT("The summary names the auto-filled post-process as coming from the mesh"), Summary.Contains(TEXT("Post-process: AnimInstance (from mesh)")));
	TestTrue(TEXT("The summary names the unused attached PoseAsset and how to use it"),
		Summary.Contains(Pose->GetName()) && Summary.Contains(TEXT("pick it in the PoseAsset field")));

	FRigMapperAuthoringRigSettings Controls = Settings;
	Controls.Provider = ERigMapperAuthoringProvider::ControlCurves;
	Controls.ControlRig.Reset();
	TestTrue(TEXT("An empty Control Rig field shows the mesh default that preflight falls back to"),
		DescribeDeformationSetup(Controls).Contains(TEXT("Control Rig: MeshRig (from mesh)")));

	FRigMapperAuthoringRigSettings Frame = Settings;
	Frame.Provider = ERigMapperAuthoringProvider::AnimationFrame;
	TestFalse(TEXT("Animation Frame, which rejects PoseAssets, gets no PoseAsset hint"),
		DescribeDeformationSetup(Frame).Contains(TEXT("PoseAsset field")));

	// A second compatible PoseAsset: the hint must still say to clear the auto-filled post-process first.
	UPoseAsset* SecondPose = NewObject<UPoseAsset>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	SecondPose->SetSkeleton(Skeleton);
	WithPostProcess->GetPreviewAttachedAssetContainer().AddAttachedObject(SecondPose, TEXT("jaw"));
	InvalidateMeshDefaults(WithPath);
	const FString MultipleSummary = DescribeDeformationSetup(Settings);
	TestTrue(TEXT("With several PoseAssets and a post-process, the hint says to clear the post-process"),
		MultipleSummary.Contains(TEXT("2 compatible PoseAssets")) && MultipleSummary.Contains(TEXT("clear the post-process")));
	TestFalse(TEXT("The bare choose-one hint is not shown while a post-process is selected"),
		MultipleSummary.Contains(TEXT("choose one")));
	WithPostProcess->GetPreviewAttachedAssetContainer().RemoveAttachedObject(SecondPose, TEXT("jaw"));
	InvalidateMeshDefaults(WithPath);

	Settings.Mesh = WithoutPath;
	RefreshInheritedAssets(Settings, WithPath);
	TestTrue(TEXT("Switching to a mesh without a post-process clears the auto-filled one"), Settings.PostProcessAnimBlueprint.IsNull());
	TestTrue(TEXT("A mesh with nothing attached leaves the PoseAsset empty"), Settings.PoseAsset.IsNull());

	const FSoftObjectPath UserPick(TEXT("/Game/Test/UserPost.UserPost"));
	Settings.PostProcessAnimBlueprint = UserPick;
	Settings.Mesh = WithPath;
	RefreshInheritedAssets(Settings, WithoutPath);
	TestEqual(TEXT("A user-picked post-process survives a mesh change"),
		Settings.PostProcessAnimBlueprint.ToString(), UserPick.ToString());

	FRigMapperAuthoringRigSettings Legacy;
	Legacy.Mesh = WithPath;
	MigrateImplicitPostProcess(Legacy);
	TestEqual(TEXT("A schema-1 empty post-process field becomes the mesh's own"),
		Legacy.PostProcessAnimBlueprint.ToString(), MeshPostProcess.ToString());

	FRigMapperPoseAuthoringSession LegacySession;
	LegacySession.LoadedSchemaVersion = 1;
	LegacySession.Source.Settings.Mesh = WithPath;
	LegacySession.Target.Settings.Mesh = WithoutPath;
	FRigMapperAuthoringExampleReplay Replay;
	Replay.SourceSettings.Mesh = WithPath;
	LegacySession.ExampleReplays.Add(Replay);
	const FRigMapperSessionMigration Migration = MigrateSessionToCurrentSchema(LegacySession);
	TestTrue(TEXT("A schema-1 session is migrated"), Migration.bWasOlder);
	TestEqual(TEXT("Only fields that changed are counted"), Migration.FilledCount, 2);
	TestEqual(TEXT("A fully inspected session is marked current"), LegacySession.LoadedSchemaVersion,
		FRigMapperPoseAuthoringSession::SchemaVersion);
	TestEqual(TEXT("Session migration fills the source side"),
		LegacySession.Source.Settings.PostProcessAnimBlueprint.ToString(), MeshPostProcess.ToString());
	TestTrue(TEXT("A mesh without a post-process stays empty after migration"), LegacySession.Target.Settings.PostProcessAnimBlueprint.IsNull());
	TestEqual(TEXT("Session migration fills example replays"),
		LegacySession.ExampleReplays[0].SourceSettings.PostProcessAnimBlueprint.ToString(), MeshPostProcess.ToString());

	FRigMapperAuthoringRigSettings LegacyWithPose;
	LegacyWithPose.Mesh = WithPath;
	LegacyWithPose.PoseAsset = FSoftObjectPath(Pose);
	MigrateImplicitPostProcess(LegacyWithPose);
	TestTrue(TEXT("A schema-1 PoseAsset session keeps post-process off"), LegacyWithPose.PostProcessAnimBlueprint.IsNull());

	// Migration is all or nothing: one path that is not a loadable skeletal mesh leaves the whole
	// session untouched at its old version, so no field is half-migrated.
	FRigMapperPoseAuthoringSession Uninspectable;
	Uninspectable.LoadedSchemaVersion = 1;
	Uninspectable.Source.Settings.Mesh = WithPath;
	FRigMapperAuthoringExampleReplay BrokenReplay;
	BrokenReplay.TargetSettings.Mesh = FSoftObjectPath(Skeleton);
	Uninspectable.ExampleReplays.Add(BrokenReplay);
	const FRigMapperSessionMigration Refused = MigrateSessionToCurrentSchema(Uninspectable);
	TestEqual(TEXT("The non-mesh path is reported"), Refused.UninspectableMeshes.Num(), 1);
	TestEqual(TEXT("Nothing is counted as filled when migration is refused"), Refused.FilledCount, 0);
	TestEqual(TEXT("A refused session keeps schema 1"), Uninspectable.LoadedSchemaVersion, 1);
	TestTrue(TEXT("A refused session is not partly migrated"), Uninspectable.Source.Settings.PostProcessAnimBlueprint.IsNull());

	// A previous mesh that exists only on disk: save one, drop it from memory, then change meshes.
	// Its auto-filled value is recognized only if RefreshInheritedAssets loads it. Runs last because
	// the garbage collection below also frees this test's other transient objects.
	const FString PackageName = FString::Printf(TEXT("/Temp/RigMapperTests/OnDiskMesh_%s"), *FGuid::NewGuid().ToString());
	const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
	const FSoftObjectPath OnDiskPath(PackageName + TEXT(".OnDiskMesh"));
	// Detaches the linker (which holds the file open) and frees the package, whether it is the
	// original or the copy RefreshInheritedAssets loads back from disk.
	const TFunction<void()> UnloadFixture = [&PackageName]()
	{
		if (UPackage* Loaded = FindPackage(nullptr, *PackageName))
		{
			ResetLoaders(Loaded);
			ForEachObjectWithPackage(Loaded, [](UObject* Object)
			{
				Object->ClearFlags(RF_Standalone);
				Object->MarkAsGarbage();
				return true;
			}, EGetObjectsFlags::None);
			Loaded->ClearFlags(RF_Standalone);
			Loaded->MarkAsGarbage();
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, true);
		}
	};
	// Runs on every exit path, including the early returns below.
	ON_SCOPE_EXIT
	{
		InvalidateMeshDefaults(OnDiskPath);
		UnloadFixture();
		if (IFileManager::Get().FileExists(*Filename) && !IFileManager::Get().Delete(*Filename, false, true, true))
		{
			AddWarning(FString::Printf(TEXT("Could not delete test fixture %s"), *Filename));
		}
	};
	UPackage* Package = CreatePackage(*PackageName);
	USkeletalMesh* OnDisk = NewObject<USkeletalMesh>(Package, TEXT("OnDiskMesh"), RF_Public | RF_Standalone);
	OnDisk->SetPostProcessAnimBlueprint(UAnimInstance::StaticClass());
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	const bool bSaved = UPackage::SavePackage(Package, OnDisk, *Filename, SaveArgs);
	OnDisk = nullptr;
	Package = nullptr;
	UnloadFixture();
	if (!TestTrue(TEXT("On-disk mesh fixture saves"), bSaved)
		|| !TestNull(TEXT("The fixture mesh is no longer in memory"), OnDiskPath.ResolveObject()))
	{
		return false;
	}
	// The fixture mesh has no LODs, so loading it back can log an out-of-range Min LOD. It is not required:
	// automation can suppress warnings, and the engine message is not what this test checks.
	AddExpectedMessagePlain(TEXT("Min LOD value of 0 is out of range"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	FRigMapperAuthoringRigSettings FromDisk;
	FromDisk.Mesh = WithoutPath;
	FromDisk.PostProcessAnimBlueprint = MeshPostProcess;
	RefreshInheritedAssets(FromDisk, OnDiskPath);
	TestTrue(TEXT("An on-disk previous mesh's auto-filled post-process is dropped, not carried over"),
		FromDisk.PostProcessAnimBlueprint.IsNull());
	return true;
}

#endif
