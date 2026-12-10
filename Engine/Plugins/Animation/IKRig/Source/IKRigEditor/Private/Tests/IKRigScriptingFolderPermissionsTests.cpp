// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

#include "Animation/AnimSequence.h"
#include "Animation/PoseAsset.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "ContentBrowserDataSubsystem.h"
#include "IAssetTools.h"
#include "IContentBrowserDataModule.h"
#include "Misc/NamePermissionList.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include "RetargetEditor/IKRetargetBatchOperation.h"
#include "RetargetEditor/IKRetargeterController.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/RetargetOps/PinBoneOp.h"
#include "Rig/IKRigDefinition.h"
#include "RigEditor/IKRigDefinitionFactory.h"

#include "IKRigScriptingTestUtils.h"

// These tests cover the script functions that create assets (CreateNewIKRigAsset, the batch retarget and the retarget pose export): they
// check the editor's writable folder permissions, as the Content Browser does, and refuse a folder the project does not let anyone write to
// (as UEFN restricts folders), creating nothing. The tests deny one folder of the test mount (see FScopedTestMount) for their scope.

namespace UE::IKRigEditor::Tests::FolderPermissions
{
	static const FName PermissionOwner = TEXT("IKRigScriptingFolderPermissionsTests");

	// Denies writes to InFolder, as a project that restricts folders does, for the scope, and removes exactly those entries when the scope ends
	// (however the test returns). It also allows the test mount's root, as the AssetTools writable folder test does for its root, so the rest of
	// the mount stays writable in projects that only allow listed folders. Declare it after the FScopedTestMount.
	struct FScopedReadOnlyFolder
	{
		FString Folder;
		FString MountRoot;

		explicit FScopedReadOnlyFolder(const FString& InFolder)
			: Folder(InFolder)
		{
			// "/Mount/Sub/Folder" -> "/Mount"
			const int32 SecondSlash = Folder.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromStart, 1);
			MountRoot = SecondSlash != INDEX_NONE ? Folder.Left(SecondSlash) : Folder;
			const TSharedRef<FPathPermissionList>& WritableFolders = IAssetTools::Get().GetWritableFolderPermissionList();
			WritableFolders->AddAllowListItem(PermissionOwner, FStringView(MountRoot));
			WritableFolders->AddDenyListItem(PermissionOwner, FStringView(Folder));
		}

		~FScopedReadOnlyFolder()
		{
			const TSharedRef<FPathPermissionList>& WritableFolders = IAssetTools::Get().GetWritableFolderPermissionList();
			WritableFolders->RemoveDenyListItem(PermissionOwner, FStringView(Folder));
			WritableFolders->RemoveAllowListItem(PermissionOwner, FStringView(MountRoot));
		}

		UE_NONCOPYABLE(FScopedReadOnlyFolder);
	};

	inline bool IsFolderWritable(const FString& InFolder)
	{
		return IAssetTools::Get().AllPassWritableFolderFilter({ InFolder });
	}

	// The refusals log a warning for native callers and raise a script error, and the batches that run log the warning animation compression
	// gives for a copy of a sequence made in memory. Registered as expected so the tests also pass where log warnings are errors. The patterns
	// also apply to the text of a failed assertion, so do not quote a raised message in one.
	inline void ExpectFolderPermissionWarnings(FAutomationTestBase& Test)
	{
		ExpectRefusalWarnings(Test);
		static const TCHAR* const Warnings[] =
		{
			TEXT("CreateNewIKRigAsset: "), TEXT("RunBatchRetargetWithResults: "), TEXT("ExportRetargetPoseToPoseAsset: "),
			TEXT("EnsureDependenciesAreLoaded: [ConditionalPostLoad Dependency]"),
		};
		for (const TCHAR* Warning : Warnings)
		{
			Test.AddExpectedMessagePlain(Warning, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		}
	}

	// The number of assets the asset registry knows in InFolder and below, in memory or on disk
	inline int32 CountAssetsInFolder(const FString& InFolder)
	{
		TArray<FAssetData> Assets;
		FAssetRegistryModule::GetRegistry().GetAssetsByPath(FName(*InFolder), Assets, true);
		return Assets.Num();
	}

	// lets a created asset and its package go away with the test, clean, so the editor never offers to save them
	inline void ReleaseCreatedAsset(UObject* InAsset)
	{
		if (!InAsset)
		{
			return;
		}
		UPackage* Package = InAsset->GetPackage();
		FAssetRegistryModule::AssetDeleted(InAsset);
		InAsset->ClearFlags(RF_Standalone | RF_Public);
		InAsset->MarkAsGarbage();
		if (Package)
		{
			Package->SetDirtyFlag(false);
			Package->MarkAsGarbage();
		}
	}

	// The virtual path the Content Browser shows for an internal folder, or an empty string if it shows the folder under its internal path
	inline FString GetVirtualFolder(const FString& InInternalFolder)
	{
		const IContentBrowserDataModule* ContentBrowserDataModule = IContentBrowserDataModule::GetPtr();
		UContentBrowserDataSubsystem* ContentBrowserData = ContentBrowserDataModule ? ContentBrowserDataModule->GetSubsystem() : nullptr;
		if (!ContentBrowserData)
		{
			return FString();
		}
		TStringBuilder<256> VirtualFolder;
		ContentBrowserData->ConvertInternalPathToVirtual(InInternalFolder, VirtualFolder);
		const FString Virtual(VirtualFolder.ToView());
		return Virtual == InInternalFolder ? FString() : Virtual;
	}

	// A batch that runs makes the target mesh the retarget source of each copy, which the engine refuses (with an ensure) for a transient
	// mesh, and the test characters are transient. Clears the flag on the target mesh for the scope.
	struct FScopedBatchTargetMesh
	{
		TObjectPtr<USkeletalMesh> Mesh;
		explicit FScopedBatchTargetMesh(USkeletalMesh* InMesh) : Mesh(InMesh) { if (Mesh) { Mesh->ClearFlags(RF_Transient); } }
		~FScopedBatchTargetMesh() { if (Mesh) { Mesh->SetFlags(RF_Transient); } }
	};

	// A one-frame sequence in a package of its own in InFolder, known to the asset registry, as a source for a batch that writes next to it
	inline UAnimSequence* MakeSequenceInFolder(USkeleton* InSkeleton, const FString& InFolder, const TCHAR* InName)
	{
		UPackage* Package = CreatePackage(*(InFolder / InName));
		if (!Package)
		{
			return nullptr;
		}
		UAnimSequence* Sequence = NewObject<UAnimSequence>(Package, InName, RF_Public | RF_Standalone);
		Sequence->SetSkeleton(InSkeleton);

		const TArray<FVector3f> Positions = { FVector3f(0.0f, 0.0f, 100.0f), FVector3f(0.0f, 0.0f, 101.0f) };
		const TArray<FQuat4f> Rotations = { FQuat4f::Identity, FQuat4f::Identity };
		const TArray<FVector3f> Scales = { FVector3f::OneVector, FVector3f::OneVector };
		IAnimationDataController& DataController = Sequence->GetController();
		DataController.OpenBracket(NSLOCTEXT("IKRigScriptingFolderPermissionsTests", "MakeSequenceInFolder", "Create sequence"), false);
		DataController.InitializeModel();
		DataController.SetFrameRate(FFrameRate(30, 1), false);
		DataController.SetNumberOfFrames(1, false);
		DataController.AddBoneCurve(TEXT("Pelvis"), false);
		DataController.SetBoneTrackKeys(TEXT("Pelvis"), Positions, Rotations, Scales, false);
		DataController.NotifyPopulated();
		DataController.CloseBracket(false);
		FAssetRegistryModule::AssetCreated(Sequence);
		return Sequence;
	}

	// a batch input set up to retarget from the fixture's source character to its target, into InTargetPath
	inline FIKRetargetBatchOperationInputs MakeFolderBatchInputs(const FTestRetargeter& Fixture, const TArray<FAssetData>& Assets, const FString& InTargetPath)
	{
		FIKRetargetBatchOperationInputs Inputs;
		Inputs.AssetsToRetarget = Assets;
		Inputs.SourceMesh = Fixture.Source.Mesh.Get();
		Inputs.TargetMesh = Fixture.Target.Mesh.Get();
		Inputs.IKRetargetAsset = Fixture.Retargeter.Get();
		Inputs.TargetPath = InTargetPath;
		Inputs.bIncludeReferencedAssets = false;
		return Inputs;
	}

	// True if Raised names the function and the folder, and says the folder is not writable
	inline bool IsFolderRefusal(const FString& Raised, const TCHAR* InFunctionName, const FString& InFolder)
	{
		return Raised.Contains(FString(InFunctionName) + TEXT(": "))
			&& Raised.Contains(InFolder)
			&& Raised.Contains(TEXT("not writable"));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigFolderPermissionsCreateIKRigTest, "Animation.IKRig.Scripting.FolderPermissions.CreateIKRigRefusesReadOnlyFolder", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRigFolderPermissionsCreateIKRigTest, "Animation.IKRig.Scripting.FolderPermissions.CreateIKRigRefusesReadOnlyFolder", TEXT("[Retargeting]"))

bool FIKRigFolderPermissionsCreateIKRigTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::FolderPermissions;
	ExpectFolderPermissionWarnings(*this);
	FScopedTestMount Mount;
	const FString ReadOnlyFolder = TEXT("/IKRigScriptingTests/ReadOnlyCreate");
	const FScopedReadOnlyFolder ReadOnly(ReadOnlyFolder);
	if (!TestFalse(TEXT("The denied folder is not writable"), IsFolderWritable(ReadOnlyFolder)))
	{
		return false;
	}

	// the folder, with a trailing slash, and a folder below it are all refused, and nothing is created in any of them
	struct FCreateCase
	{
		FString PackagePath;
		FString Folder;
	};
	const TArray<FCreateCase> Cases =
	{
		{ ReadOnlyFolder, ReadOnlyFolder },
		{ ReadOnlyFolder + TEXT("/"), ReadOnlyFolder },
		{ ReadOnlyFolder / TEXT("Rigs"), ReadOnlyFolder / TEXT("Rigs") },
	};
	for (const FCreateCase& Case : Cases)
	{
		UIKRigDefinition* Created = nullptr;
		const FString Raised = CaptureScriptErrors([&]() { Created = UIKRigDefinitionFactory::CreateNewIKRigAsset(Case.PackagePath, TEXT("IK_Refused")); });
		ON_SCOPE_EXIT { ReleaseCreatedAsset(Created); };
		TestTrue(*FString::Printf(TEXT("Creating an IK Rig in %s raises a script error naming the function and the folder"), *Case.PackagePath),
			IsFolderRefusal(Raised, TEXT("CreateNewIKRigAsset"), Case.Folder));
		TestNull(*FString::Printf(TEXT("Creating an IK Rig in %s returns None"), *Case.PackagePath), Created);
		TestNull(*FString::Printf(TEXT("Creating an IK Rig in %s creates no package"), *Case.PackagePath), FindPackage(nullptr, *(Case.Folder / TEXT("IK_Refused"))));
	}
	TestEqual(TEXT("Nothing is created in the denied folder"), CountAssetsInFolder(ReadOnlyFolder), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigFolderPermissionsBatchRetargetTest, "Animation.IKRig.Scripting.FolderPermissions.BatchRetargetRefusesReadOnlyFolder", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRigFolderPermissionsBatchRetargetTest, "Animation.IKRig.Scripting.FolderPermissions.BatchRetargetRefusesReadOnlyFolder", TEXT("[Retargeting]"))

bool FIKRigFolderPermissionsBatchRetargetTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::FolderPermissions;
	ExpectFolderPermissionWarnings(*this);
	FScopedTestMount Mount;
	const FString ReadOnlyFolder = TEXT("/IKRigScriptingTests/ReadOnlyBatch");
	const FScopedReadOnlyFolder ReadOnly(ReadOnlyFolder);
	if (!TestFalse(TEXT("The denied folder is not writable"), IsFolderWritable(ReadOnlyFolder)))
	{
		return false;
	}

	FTestRetargeter Fixture;
	UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller) || !Fixture.Controller || !TestNotNull(TEXT("Retargeter"), Retargeter) || !Retargeter)
	{
		return false;
	}
	Fixture.Controller->AddRetargetOp(FIKRetargetPinBoneOp::StaticStruct());
	FScopedBatchTargetMesh BatchTargetMesh(Fixture.Target.Mesh.Get());

	TStrongObjectPtr<UAnimSequence> Sequence(MakeSequence(Fixture.Source.Skeleton.Get()));
	const FAssetData SourceData(Sequence.Get());
	const int32 RetargeterVersion = Retargeter->GetVersion();
	const TCHAR* const Prefix = TEXT("IKRigReadOnly_");
	const FString CopyName = Prefix + Sequence->GetName();

	// the denied folder as a package path, with a trailing slash, and as the virtual path the Content Browser shows for it, which the batch
	// resolves to the denied folder before it checks it
	TArray<FString> TargetPaths = { ReadOnlyFolder, ReadOnlyFolder + TEXT("/") };
	const FString VirtualFolder = GetVirtualFolder(ReadOnlyFolder);
	if (VirtualFolder.IsEmpty())
	{
		AddInfo(TEXT("The Content Browser shows the test mount under its package path, so there is no virtual path to check"));
	}
	else
	{
		AddInfo(FString::Printf(TEXT("The denied folder shows as %s"), *VirtualFolder));
		TargetPaths.Add(VirtualFolder);
	}

	for (const FString& TargetPath : TargetPaths)
	{
		FIKRetargetBatchOperationInputs Inputs = MakeFolderBatchInputs(Fixture, { SourceData }, TargetPath);
		Inputs.Prefix = Prefix;

		TArray<FIKRetargetBatchAssetResult> Results;
		FString Raised = CaptureScriptErrors([&]() { Results = UIKRetargetBatchOperation::RunBatchRetargetWithResults(Inputs); });
		TestTrue(*FString::Printf(TEXT("RunBatchRetargetWithResults into %s raises a script error naming the function and the denied folder"), *TargetPath),
			IsFolderRefusal(Raised, TEXT("RunBatchRetargetWithResults"), ReadOnlyFolder));
		TestEqual(*FString::Printf(TEXT("RunBatchRetargetWithResults into %s returns no results"), *TargetPath), Results.Num(), 0);

		TArray<FAssetData> NewAssets;
		Raised = CaptureScriptErrors([&]() { NewAssets = UIKRetargetBatchOperation::RunBatchRetarget(Inputs); });
		TestTrue(*FString::Printf(TEXT("RunBatchRetarget into %s raises a script error naming the function and the denied folder"), *TargetPath),
			IsFolderRefusal(Raised, TEXT("RunBatchRetarget"), ReadOnlyFolder));
		TestEqual(*FString::Printf(TEXT("RunBatchRetarget into %s returns nothing"), *TargetPath), NewAssets.Num(), 0);

		TestNull(*FString::Printf(TEXT("No copy of the sequence is made for %s"), *TargetPath), FindFirstObject<UAnimSequence>(*CopyName, EFindFirstObjectOptions::ExactClass));
	}
	TestEqual(TEXT("Nothing is created in the denied folder"), CountAssetsInFolder(ReadOnlyFolder), 0);

	// with bUseSourcePath, the copies go next to their sources: a source in the denied folder is refused, whatever TargetPath says
	UAnimSequence* SourceInReadOnly = MakeSequenceInFolder(Fixture.Source.Skeleton.Get(), ReadOnlyFolder, TEXT("IKRigReadOnlySource"));
	ON_SCOPE_EXIT { ReleaseCreatedAsset(SourceInReadOnly); };
	if (!TestNotNull(TEXT("A source sequence in the denied folder"), SourceInReadOnly) || !SourceInReadOnly)
	{
		return false;
	}
	const FAssetData SourceInReadOnlyData(SourceInReadOnly);
	const int32 AssetsBefore = CountAssetsInFolder(ReadOnlyFolder);
	{
		FIKRetargetBatchOperationInputs Inputs = MakeFolderBatchInputs(Fixture, { SourceInReadOnlyData }, TEXT("/IKRigScriptingTests"));
		Inputs.Prefix = Prefix;
		Inputs.bUseSourcePath = true;
		const FString SourceCopyName = Prefix + SourceInReadOnly->GetName();

		TArray<FIKRetargetBatchAssetResult> Results;
		FString Raised = CaptureScriptErrors([&]() { Results = UIKRetargetBatchOperation::RunBatchRetargetWithResults(Inputs); });
		TestTrue(TEXT("RunBatchRetargetWithResults in the source folder of a source in the denied folder raises a script error naming the function and the folder"),
			IsFolderRefusal(Raised, TEXT("RunBatchRetargetWithResults"), ReadOnlyFolder));
		TestEqual(TEXT("RunBatchRetargetWithResults in a denied source folder returns no results"), Results.Num(), 0);

		TArray<FAssetData> NewAssets;
		Raised = CaptureScriptErrors([&]() { NewAssets = UIKRetargetBatchOperation::RunBatchRetarget(Inputs); });
		TestTrue(TEXT("RunBatchRetarget in the source folder of a source in the denied folder raises a script error naming the function and the folder"),
			IsFolderRefusal(Raised, TEXT("RunBatchRetarget"), ReadOnlyFolder));
		TestEqual(TEXT("RunBatchRetarget in a denied source folder returns nothing"), NewAssets.Num(), 0);

		TestNull(TEXT("No copy of the source in the denied folder is made"), FindFirstObject<UAnimSequence>(*SourceCopyName, EFindFirstObjectOptions::ExactClass));
		TestEqual(TEXT("Nothing is added to the denied source folder"), CountAssetsInFolder(ReadOnlyFolder), AssetsBefore);
	}

	// the sources and the retargeter are as they were
	TestTrue(TEXT("The source sequence keeps its skeleton"), Sequence->GetSkeleton() == Fixture.Source.Skeleton.Get());
	TestTrue(TEXT("The source in the denied folder keeps its skeleton"), SourceInReadOnly->GetSkeleton() == Fixture.Source.Skeleton.Get());
	TestTrue(TEXT("The source in the denied folder is still there"), FAssetData(SourceInReadOnly) == SourceInReadOnlyData);
	TestEqual(TEXT("The retargeter is not touched"), Retargeter->GetVersion(), RetargeterVersion);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigFolderPermissionsPoseExportTest, "Animation.IKRig.Scripting.FolderPermissions.PoseExportRefusesReadOnlyFolder", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRigFolderPermissionsPoseExportTest, "Animation.IKRig.Scripting.FolderPermissions.PoseExportRefusesReadOnlyFolder", TEXT("[Retargeting]"))

bool FIKRigFolderPermissionsPoseExportTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::FolderPermissions;
	ExpectFolderPermissionWarnings(*this);
	FScopedTestMount Mount;
	const FString ReadOnlyFolder = TEXT("/IKRigScriptingTests/ReadOnlyPose");
	const FScopedReadOnlyFolder ReadOnly(ReadOnlyFolder);
	if (!TestFalse(TEXT("The denied folder is not writable"), IsFolderWritable(ReadOnlyFolder)))
	{
		return false;
	}

	FTestRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller || !TestNotNull(TEXT("Retargeter"), Retargeter) || !Retargeter)
	{
		return false;
	}
	const ERetargetSourceOrTarget Target = ERetargetSourceOrTarget::Target;
	const FName PoseName = Controller->GetCurrentRetargetPoseName(Target);
	const int32 RetargeterVersion = Retargeter->GetVersion();

	// the denied folder's package path, and the virtual path the Content Browser shows for it, which the export resolves before it checks
	TArray<FString> AssetPaths = { ReadOnlyFolder / TEXT("PA_Refused") };
	const FString VirtualFolder = GetVirtualFolder(ReadOnlyFolder);
	if (VirtualFolder.IsEmpty())
	{
		AddInfo(TEXT("The Content Browser shows the test mount under its package path, so there is no virtual path to check"));
	}
	else
	{
		AddInfo(FString::Printf(TEXT("The denied folder shows as %s"), *VirtualFolder));
		AssetPaths.Add(VirtualFolder / TEXT("PA_Refused"));
	}

	for (const FString& AssetPath : AssetPaths)
	{
		UPoseAsset* Exported = nullptr;
		const FString Raised = CaptureScriptErrors([&]() { Exported = Controller->ExportRetargetPoseToPoseAsset(PoseName, Target, AssetPath); });
		ON_SCOPE_EXIT { ReleaseCreatedAsset(Exported); };
		TestTrue(*FString::Printf(TEXT("Exporting to %s raises a script error naming the function and the denied folder"), *AssetPath),
			IsFolderRefusal(Raised, TEXT("ExportRetargetPoseToPoseAsset"), ReadOnlyFolder));
		TestNull(*FString::Printf(TEXT("Exporting to %s returns None"), *AssetPath), Exported);
	}
	TestNull(TEXT("No package is created in the denied folder"), FindPackage(nullptr, *(ReadOnlyFolder / TEXT("PA_Refused"))));
	TestEqual(TEXT("Nothing is created in the denied folder"), CountAssetsInFolder(ReadOnlyFolder), 0);
	TestEqual(TEXT("The retargeter is not touched"), Retargeter->GetVersion(), RetargeterVersion);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigFolderPermissionsWritableFolderTest, "Animation.IKRig.Scripting.FolderPermissions.WritableFolderStillWrites", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRigFolderPermissionsWritableFolderTest, "Animation.IKRig.Scripting.FolderPermissions.WritableFolderStillWrites", TEXT("[Retargeting]"))

bool FIKRigFolderPermissionsWritableFolderTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::FolderPermissions;
	ExpectFolderPermissionWarnings(*this);
	FScopedTestMount Mount;

	// another folder of the mount is denied, as in a project that restricts some folders; the writable one behaves as it always has
	const FString ReadOnlyFolder = TEXT("/IKRigScriptingTests/ReadOnlyOther");
	const FString WritableFolder = TEXT("/IKRigScriptingTests/Writable");
	const FScopedReadOnlyFolder ReadOnly(ReadOnlyFolder);
	if (!TestFalse(TEXT("The denied folder is not writable"), IsFolderWritable(ReadOnlyFolder))
		|| !TestTrue(TEXT("The other folder is writable"), IsFolderWritable(WritableFolder)))
	{
		return false;
	}

	// CreateNewIKRigAsset
	{
		UIKRigDefinition* Created = nullptr;
		const FString Raised = CaptureScriptErrors([&]() { Created = UIKRigDefinitionFactory::CreateNewIKRigAsset(WritableFolder, TEXT("IK_Allowed")); });
		ON_SCOPE_EXIT { ReleaseCreatedAsset(Created); };
		TestRaisedNothing(*this, TEXT("Creating an IK Rig in a writable folder raises nothing"), Raised);
		if (TestNotNull(TEXT("Creating an IK Rig in a writable folder returns it"), Created) && Created)
		{
			const UPackage* Package = Created->GetPackage();
			TestTrue(TEXT("The IK Rig is created in the writable folder"), Package && FPackageName::GetLongPackagePath(Package->GetName()) == WritableFolder);
		}
	}

	// the batch, into the writable folder, with both functions
	FTestRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller)
	{
		return false;
	}
	Controller->AddRetargetOp(FIKRetargetPinBoneOp::StaticStruct());
	FScopedBatchTargetMesh BatchTargetMesh(Fixture.Target.Mesh.Get());
	TStrongObjectPtr<UAnimSequence> Sequence(MakeSequence(Fixture.Source.Skeleton.Get()));
	{
		const FIKRetargetBatchOperationInputs Inputs = MakeFolderBatchInputs(Fixture, { FAssetData(Sequence.Get()) }, WritableFolder);
		TArray<FIKRetargetBatchAssetResult> Results;
		FString Raised = CaptureScriptErrors([&]() { Results = UIKRetargetBatchOperation::RunBatchRetargetWithResults(Inputs); });
		TestRaisedNothing(*this, TEXT("RunBatchRetargetWithResults into a writable folder raises nothing"), Raised);
		if (TestEqual(TEXT("RunBatchRetargetWithResults into a writable folder has one result"), Results.Num(), 1))
		{
			TestEqual(TEXT("RunBatchRetargetWithResults into a writable folder retargets the sequence"), Results[0].Status, EIKRetargetBatchAssetStatus::Retargeted);
			TestEqual(TEXT("RunBatchRetargetWithResults puts the copy in the writable folder"), Results[0].RetargetedAsset.PackagePath.ToString(), WritableFolder);
		}
		for (const FIKRetargetBatchAssetResult& Result : Results)
		{
			ReleaseCreatedAsset(Result.RetargetedAsset.FastGetAsset());
		}

		TArray<FAssetData> NewAssets;
		Raised = CaptureScriptErrors([&]() { NewAssets = UIKRetargetBatchOperation::RunBatchRetarget(Inputs); });
		TestRaisedNothing(*this, TEXT("RunBatchRetarget into a writable folder raises nothing"), Raised);
		if (TestEqual(TEXT("RunBatchRetarget into a writable folder creates one copy"), NewAssets.Num(), 1))
		{
			TestEqual(TEXT("RunBatchRetarget puts the copy in the writable folder"), NewAssets[0].PackagePath.ToString(), WritableFolder);
		}
		for (const FAssetData& NewAsset : NewAssets)
		{
			ReleaseCreatedAsset(NewAsset.FastGetAsset());
		}
	}

	// with bUseSourcePath the target path is ignored, so a denied target path does not stop a batch next to a source in a writable folder
	UAnimSequence* SourceInWritable = MakeSequenceInFolder(Fixture.Source.Skeleton.Get(), WritableFolder, TEXT("IKRigWritableSource"));
	ON_SCOPE_EXIT { ReleaseCreatedAsset(SourceInWritable); };
	if (TestNotNull(TEXT("A source sequence in the writable folder"), SourceInWritable) && SourceInWritable)
	{
		FIKRetargetBatchOperationInputs Inputs = MakeFolderBatchInputs(Fixture, { FAssetData(SourceInWritable) }, ReadOnlyFolder);
		Inputs.bUseSourcePath = true;
		Inputs.Prefix = TEXT("IKRigNextToSource_");
		TArray<FAssetData> NewAssets;
		const FString Raised = CaptureScriptErrors([&]() { NewAssets = UIKRetargetBatchOperation::RunBatchRetarget(Inputs); });
		TestRaisedNothing(*this, TEXT("A batch in the source folder raises nothing, whatever the target path"), Raised);
		if (TestEqual(TEXT("A batch in the source folder creates one copy"), NewAssets.Num(), 1))
		{
			TestEqual(TEXT("A batch in the source folder puts the copy next to the source"), NewAssets[0].PackagePath.ToString(), WritableFolder);
		}
		for (const FAssetData& NewAsset : NewAssets)
		{
			ReleaseCreatedAsset(NewAsset.FastGetAsset());
		}
		TestEqual(TEXT("Nothing is created in the denied target path"), CountAssetsInFolder(ReadOnlyFolder), 0);
	}

	// the retarget pose export
	{
		UPoseAsset* Exported = nullptr;
		const FString AssetPath = WritableFolder / TEXT("PA_Allowed");
		const FString Raised = CaptureScriptErrors([&]() { Exported = Controller->ExportRetargetPoseToPoseAsset(Controller->GetCurrentRetargetPoseName(ERetargetSourceOrTarget::Target), ERetargetSourceOrTarget::Target, AssetPath); });
		ON_SCOPE_EXIT { ReleaseCreatedAsset(Exported); };
		TestRaisedNothing(*this, TEXT("Exporting a retarget pose to a writable folder raises nothing"), Raised);
		if (TestNotNull(TEXT("Exporting a retarget pose to a writable folder returns the Pose Asset"), Exported) && Exported)
		{
			const UPackage* Package = Exported->GetPackage();
			TestTrue(TEXT("The Pose Asset is created at the asset path"), Package && Package->GetName() == AssetPath);
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
