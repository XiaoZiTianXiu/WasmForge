// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"

#include "AnimPose.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "Misc/NamePermissionList.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include "RetargetEditor/IKRetargetBatchOperation.h"
#include "RetargetEditor/IKRetargetEvaluationSubsystem.h"
#include "RetargetEditor/IKRetargeterController.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/RetargetOps/PinBoneOp.h"
#include "Rig/IKRigDefinition.h"

#include "IKRigScriptingTestUtils.h"

// the evaluation functions and AutoGenerateRetargetAssets are marked UE_EXPERIMENTAL, and these tests call them on purpose
PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS

// These tests cover the script functions that read assets (the batch retarget, the evaluation subsystem and AutoGenerateRetargetAssets): they
// check the editor's folder permission list, as the Content Browser does, and refuse an asset in a folder the project does not let anyone see
// changing nothing. The tests hide one folder of the test mount (see FScopedTestMount) for their scope, and move the
// assets they hide into it; everything is built in memory.

namespace UE::IKRigEditor::Tests::FolderVisibility
{
	static const FName PermissionOwner = TEXT("IKRigScriptingFolderVisibilityTests");
	static const TCHAR* const HiddenFolder = TEXT("/IKRigScriptingTests/Hidden");
	static const TCHAR* const VisibleFolder = TEXT("/IKRigScriptingTests/Visible");

	// Hides InFolder, as a project that restricts folders does, for the scope, and removes exactly those entries when the scope ends (however the
	// test returns). It also allows the test mount's root, as the writable folder tests do, so the rest of the mount stays visible in projects
	// that only allow listed folders. Declare it after the FScopedTestMount.
	// The editor's asset reference filter is unbound for the scope too, and its binding restored after: a project's filter (a domain filter, for
	// one) does not know the test mount, and the setters the tests call ask it.
	struct FScopedHiddenFolder
	{
		FString Folder;
		FString MountRoot;
		UEditorEngine::FOnMakeAssetReferenceFilter PreviousReferenceFilter;

		explicit FScopedHiddenFolder(const FString& InFolder)
			: Folder(InFolder)
		{
			if (GEditor)
			{
				PreviousReferenceFilter = GEditor->OnMakeAssetReferenceFilter();
				GEditor->OnMakeAssetReferenceFilter().Unbind();
			}
			// "/Mount/Sub/Folder" -> "/Mount"
			const int32 SecondSlash = Folder.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromStart, 1);
			MountRoot = SecondSlash != INDEX_NONE ? Folder.Left(SecondSlash) : Folder;
			const TSharedRef<FPathPermissionList>& VisibleFolders = IAssetTools::Get().GetFolderPermissionList();
			VisibleFolders->AddAllowListItem(PermissionOwner, FStringView(MountRoot));
			VisibleFolders->AddDenyListItem(PermissionOwner, FStringView(Folder));
		}

		~FScopedHiddenFolder()
		{
			const TSharedRef<FPathPermissionList>& VisibleFolders = IAssetTools::Get().GetFolderPermissionList();
			VisibleFolders->RemoveDenyListItem(PermissionOwner, FStringView(Folder));
			VisibleFolders->RemoveAllowListItem(PermissionOwner, FStringView(MountRoot));
			if (GEditor)
			{
				GEditor->OnMakeAssetReferenceFilter() = PreviousReferenceFilter;
			}
		}

		UE_NONCOPYABLE(FScopedHiddenFolder);
	};

	inline bool IsFolderVisible(const FString& InFolder)
	{
		return IAssetTools::Get().GetFolderPermissionList()->PassesStartsWithFilter(InFolder);
	}

	// The refusals log a warning for native callers and raise a script error, and the batches that run log the warnings animation compression
	// and the curve ops give for a copy of a sequence made in memory. Registered as expected so the tests also pass where log warnings are
	// errors. The patterns also apply to the text of a failed assertion, so do not quote a raised message in one.
	inline void ExpectVisibilityWarnings(FAutomationTestBase& Test)
	{
		ExpectRefusalWarnings(Test);
		static const TCHAR* const Warnings[] =
		{
			TEXT("RunBatchRetargetWithResults: "), TEXT("RetargetPose: "), TEXT("RetargetFrame: "), TEXT("RetargetFrames: "), TEXT("SolveIKRig: "),
			TEXT("AutoGenerateRetargetAssets: "), TEXT("Could not auto-generate retarget assets"),
			TEXT("EnsureDependenciesAreLoaded: [ConditionalPostLoad Dependency]"), TEXT("No animation curves found for retargeting in Anim Sequence: "),
		};
		for (const TCHAR* Warning : Warnings)
		{
			Test.AddExpectedMessagePlain(Warning, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		}
	}

	// Moves an object built in memory into a new package of its own in InFolder, which only lives in memory
	inline bool MoveIntoFolder(UObject* InObject, const TCHAR* InFolder)
	{
		if (!InObject)
		{
			return false;
		}
		UPackage* Package = CreatePackage(*FString::Printf(TEXT("%s/%s_%s"), InFolder, *InObject->GetName(), *FGuid::NewGuid().ToString()));
		if (!Package)
		{
			return false;
		}
		Package->SetFlags(RF_Transient);
		return InObject->Rename(nullptr, Package, REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
	}

	// True if Raised names the function and the asset, and says its folder cannot be seen
	inline bool IsHiddenRefusal(const FString& Raised, const TCHAR* InFunctionName, const FString& InAssetPath)
	{
		return Raised.Contains(FString(InFunctionName) + TEXT(": "))
			&& Raised.Contains(InAssetPath)
			&& Raised.Contains(TEXT("not available"));
	}

	// A batch that runs makes the target mesh the retarget source of each copy, which the engine refuses (with an ensure) for a transient mesh,
	// and the test meshes are transient. Clears the flag on the mesh for the scope.
	struct FScopedRunnableTargetMesh
	{
		TObjectPtr<USkeletalMesh> Mesh;
		explicit FScopedRunnableTargetMesh(USkeletalMesh* InMesh) : Mesh(InMesh) { if (Mesh) { Mesh->ClearFlags(RF_Transient); } }
		~FScopedRunnableTargetMesh() { if (Mesh) { Mesh->SetFlags(RF_Transient); } }
		UE_NONCOPYABLE(FScopedRunnableTargetMesh);
	};

	// a batch of the given assets from the fixture's source character to its target, into the test mount, with a prefix that names the copies
	inline FIKRetargetBatchOperationInputs MakeVisibilityBatchInputs(const FTestRetargeter& Fixture, const TArray<FAssetData>& Assets, const TCHAR* InPrefix)
	{
		FIKRetargetBatchOperationInputs Inputs;
		Inputs.AssetsToRetarget = Assets;
		Inputs.SourceMesh = Fixture.Source.Mesh.Get();
		Inputs.TargetMesh = Fixture.Target.Mesh.Get();
		Inputs.IKRetargetAsset = Fixture.Retargeter.Get();
		Inputs.TargetPath = TEXT("/IKRigScriptingTests");
		Inputs.Prefix = InPrefix;
		Inputs.bIncludeReferencedAssets = false;
		return Inputs;
	}

	// whether a batch made a copy of the asset with the given name
	inline bool IsCopyMade(const TCHAR* InPrefix, const UObject* InSource)
	{
		return InSource && FindFirstObject<UObject>(*(FString(InPrefix) + InSource->GetName()), EFindFirstObjectOptions::None) != nullptr;
	}

	// Runs the batch with both script functions and checks that each refuses it, naming the function and InHiddenAssetPath, and makes no copy
	inline void TestBatchRefuses(FAutomationTestBase& Test, const TCHAR* InCase, const FIKRetargetBatchOperationInputs& InInputs, const FString& InHiddenAssetPath, TConstArrayView<const UObject*> InSources)
	{
		TArray<FIKRetargetBatchAssetResult> Results;
		FString Raised = CaptureScriptErrors([&]() { Results = UIKRetargetBatchOperation::RunBatchRetargetWithResults(InInputs); });
		Test.TestTrue(*FString::Printf(TEXT("%s: RunBatchRetargetWithResults raises a script error naming the function and the hidden asset"), InCase),
			IsHiddenRefusal(Raised, TEXT("RunBatchRetargetWithResults"), InHiddenAssetPath));
		Test.TestEqual(*FString::Printf(TEXT("%s: RunBatchRetargetWithResults returns no results"), InCase), Results.Num(), 0);

		TArray<FAssetData> NewAssets;
		Raised = CaptureScriptErrors([&]() { NewAssets = UIKRetargetBatchOperation::RunBatchRetarget(InInputs); });
		Test.TestTrue(*FString::Printf(TEXT("%s: RunBatchRetarget raises a script error naming the function and the hidden asset"), InCase),
			IsHiddenRefusal(Raised, TEXT("RunBatchRetarget"), InHiddenAssetPath));
		Test.TestEqual(*FString::Printf(TEXT("%s: RunBatchRetarget returns nothing"), InCase), NewAssets.Num(), 0);

		for (const UObject* Source : InSources)
		{
			Test.TestFalse(*FString::Printf(TEXT("%s: no copy of %s is made"), InCase, Source ? *Source->GetName() : TEXT("None")), IsCopyMade(*InInputs.Prefix, Source));
		}
	}

	// lets a copy made by a batch and its package go away with the test, clean, so the editor never offers to save them
	inline void ReleaseCopy(UObject* InCopy)
	{
		if (!InCopy)
		{
			return;
		}
		UPackage* Package = InCopy->GetPackage();
		FAssetRegistryModule::AssetDeleted(InCopy);
		InCopy->ClearFlags(RF_Standalone | RF_Public);
		InCopy->MarkAsGarbage();
		if (Package)
		{
			Package->SetDirtyFlag(false);
			Package->MarkAsGarbage();
		}
	}

	inline TStrongObjectPtr<UIKRetargetEvaluationSubsystem> MakeEvaluation()
	{
		return TStrongObjectPtr<UIKRetargetEvaluationSubsystem>(NewObject<UIKRetargetEvaluationSubsystem>(GetTransientPackage(), NAME_None, RF_Transient));
	}

	inline FAnimPose MakeReferencePose(USkeleton* InSkeleton)
	{
		FAnimPose Pose;
		UAnimPoseExtensions::GetReferencePose(InSkeleton, Pose);
		return Pose;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigFolderVisibilityBatchSourceTest, "Animation.IKRig.Scripting.FolderVisibility.BatchRetargetRefusesHiddenSource", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRigFolderVisibilityBatchSourceTest, "Animation.IKRig.Scripting.FolderVisibility.BatchRetargetRefusesHiddenSource", TEXT("[Retargeting]"))

bool FIKRigFolderVisibilityBatchSourceTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::FolderVisibility;
	ExpectVisibilityWarnings(*this);
	FScopedTestMount Mount;
	const FScopedHiddenFolder Hidden(HiddenFolder);
	if (!TestFalse(TEXT("The hidden folder is not visible"), IsFolderVisible(HiddenFolder)))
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
	const FScopedRunnableTargetMesh RunnableTarget(Fixture.Target.Mesh.Get());
	const int32 RetargeterVersion = Retargeter->GetVersion();

	// a batch of a visible sequence and one in the hidden folder: the whole batch is refused, and neither is copied
	TStrongObjectPtr<UAnimSequence> VisibleSequence(MakeSequence(Fixture.Source.Skeleton.Get()));
	TStrongObjectPtr<UAnimSequence> HiddenSequence(MakeSequence(Fixture.Source.Skeleton.Get()));
	if (!TestTrue(TEXT("A sequence is moved into the hidden folder"), MoveIntoFolder(HiddenSequence.Get(), HiddenFolder)))
	{
		return false;
	}
	{
		const FIKRetargetBatchOperationInputs Inputs = MakeVisibilityBatchInputs(Fixture, { FAssetData(VisibleSequence.Get()), FAssetData(HiddenSequence.Get()) }, TEXT("IKRigHiddenSource_"));
		TestBatchRefuses(*this, TEXT("A hidden source sequence"), Inputs, HiddenSequence->GetPathName(), { VisibleSequence.Get(), HiddenSequence.Get() });
	}

	// a batch onto a target mesh in the hidden folder is refused the same way
	FTestCharacter HiddenTarget;
	USkeletalMesh* HiddenMesh = HiddenTarget.Mesh.Get();
	if (!TestNotNull(TEXT("A second target mesh"), HiddenMesh) || !HiddenMesh || !TestTrue(TEXT("The mesh is moved into the hidden folder"), MoveIntoFolder(HiddenMesh, HiddenFolder)))
	{
		return false;
	}
	{
		FIKRetargetBatchOperationInputs Inputs = MakeVisibilityBatchInputs(Fixture, { FAssetData(VisibleSequence.Get()) }, TEXT("IKRigHiddenMesh_"));
		Inputs.TargetMesh = HiddenMesh;
		TestBatchRefuses(*this, TEXT("A hidden target mesh"), Inputs, HiddenMesh->GetPathName(), { VisibleSequence.Get() });
	}

	// the sources and the retargeter are as they were
	TestTrue(TEXT("The visible source keeps its skeleton"), VisibleSequence->GetSkeleton() == Fixture.Source.Skeleton.Get());
	TestTrue(TEXT("The hidden source keeps its skeleton"), HiddenSequence->GetSkeleton() == Fixture.Source.Skeleton.Get());
	TestEqual(TEXT("The retargeter is not touched"), Retargeter->GetVersion(), RetargeterVersion);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigFolderVisibilityBatchReferencedTest, "Animation.IKRig.Scripting.FolderVisibility.BatchRetargetRefusesHiddenReferencedAsset", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRigFolderVisibilityBatchReferencedTest, "Animation.IKRig.Scripting.FolderVisibility.BatchRetargetRefusesHiddenReferencedAsset", TEXT("[Retargeting]"))

bool FIKRigFolderVisibilityBatchReferencedTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::FolderVisibility;
	ExpectVisibilityWarnings(*this);
	FScopedTestMount Mount;
	const FScopedHiddenFolder Hidden(HiddenFolder);

	FTestRetargeter Fixture;
	UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller) || !Fixture.Controller || !TestNotNull(TEXT("Retargeter"), Retargeter) || !Retargeter)
	{
		return false;
	}
	Fixture.Controller->AddRetargetOp(FIKRetargetPinBoneOp::StaticStruct());
	const FScopedRunnableTargetMesh RunnableTarget(Fixture.Target.Mesh.Get());
	const int32 RetargeterVersion = Retargeter->GetVersion();

	// a visible montage whose segment plays a sequence in the hidden folder: the batch would copy the sequence with the montage
	TStrongObjectPtr<UAnimSequence> HiddenSequence(MakeSequence(Fixture.Source.Skeleton.Get()));
	if (!TestTrue(TEXT("A sequence is moved into the hidden folder"), MoveIntoFolder(HiddenSequence.Get(), HiddenFolder)))
	{
		return false;
	}
	TStrongObjectPtr<UAnimMontage> Montage(NewObject<UAnimMontage>(GetTransientPackage(), NAME_None, RF_Transient));
	Montage->SetSkeleton(Fixture.Source.Skeleton.Get());
	FSlotAnimationTrack& Track = Montage->SlotAnimTracks.AddDefaulted_GetRef();
	Track.SlotName = TEXT("DefaultSlot");
	FAnimSegment& Segment = Track.AnimTrack.AnimSegments.AddDefaulted_GetRef();
	Segment.SetAnimReference(HiddenSequence.Get(), true);
	if (!TestTrue(TEXT("The montage's segment plays the hidden sequence"), Segment.IsValid() && Segment.GetAnimReference() == HiddenSequence.Get()))
	{
		return false;
	}

	const FIKRetargetBatchOperationInputs Inputs = MakeVisibilityBatchInputs(Fixture, { FAssetData(Montage.Get()) }, TEXT("IKRigHiddenReferenced_"));
	TestBatchRefuses(*this, TEXT("A hidden sequence a montage plays"), Inputs, HiddenSequence->GetPathName(), { Montage.Get(), HiddenSequence.Get() });

	// the montage, the sequence and the retargeter are as they were
	const UAnimSequence* HiddenSequencePtr = HiddenSequence.Get();
	TestTrue(TEXT("The montage still plays the hidden sequence"), Montage->SlotAnimTracks.ContainsByPredicate([HiddenSequencePtr](const FSlotAnimationTrack& InTrack)
	{
		return InTrack.AnimTrack.AnimSegments.ContainsByPredicate([HiddenSequencePtr](const FAnimSegment& InSegment) { return InSegment.GetAnimReference() == HiddenSequencePtr; });
	}));
	TestTrue(TEXT("The montage keeps its skeleton"), Montage->GetSkeleton() == Fixture.Source.Skeleton.Get());
	TestTrue(TEXT("The hidden sequence keeps its skeleton"), HiddenSequence->GetSkeleton() == Fixture.Source.Skeleton.Get());
	TestEqual(TEXT("The retargeter is not touched"), Retargeter->GetVersion(), RetargeterVersion);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigFolderVisibilityRetargetPoseTest, "Animation.IKRig.Scripting.FolderVisibility.RetargetPoseRefusesHiddenMesh", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRigFolderVisibilityRetargetPoseTest, "Animation.IKRig.Scripting.FolderVisibility.RetargetPoseRefusesHiddenMesh", TEXT("[Retargeting]"))

bool FIKRigFolderVisibilityRetargetPoseTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::FolderVisibility;
	ExpectVisibilityWarnings(*this);
	FScopedTestMount Mount;
	const FScopedHiddenFolder Hidden(HiddenFolder);

	const TStrongObjectPtr<UIKRetargetEvaluationSubsystem> Evaluation = MakeEvaluation();
	FAlignableRetargeter Fixture;
	UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	USkeletalMesh* SourceMesh = Fixture.Source.Mesh.Get();
	if (!TestNotNull(TEXT("Retargeter"), Retargeter) || !Retargeter || !TestNotNull(TEXT("Source mesh"), SourceMesh) || !SourceMesh)
	{
		return false;
	}

	// the source mesh, passed in, is in the hidden folder
	if (!TestTrue(TEXT("The source mesh is moved into the hidden folder"), MoveIntoFolder(SourceMesh, HiddenFolder)))
	{
		return false;
	}
	const int32 RetargeterVersion = Retargeter->GetVersion();
	const FAnimPose SourcePose = MakeReferencePose(Fixture.Source.Skeleton.Get());
	FAnimPose Result;
	const FString Raised = CaptureScriptErrors([&]() { Result = Evaluation->RetargetPose(Retargeter, SourcePose, {}, SourceMesh, Fixture.Target.Mesh.Get()); });
	TestTrue(TEXT("RetargetPose with a hidden mesh raises a script error naming the function and the mesh"), IsHiddenRefusal(Raised, TEXT("RetargetPose"), SourceMesh->GetPathName()));
	TestFalse(TEXT("RetargetPose with a hidden mesh returns an empty pose"), UAnimPoseExtensions::IsValid(Result));
	TestEqual(TEXT("RetargetPose with a hidden mesh does not touch the retargeter"), Retargeter->GetVersion(), RetargeterVersion);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigFolderVisibilityRetargetFrameTest, "Animation.IKRig.Scripting.FolderVisibility.RetargetFrameRefusesHiddenSequence", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRigFolderVisibilityRetargetFrameTest, "Animation.IKRig.Scripting.FolderVisibility.RetargetFrameRefusesHiddenSequence", TEXT("[Retargeting]"))

bool FIKRigFolderVisibilityRetargetFrameTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::FolderVisibility;
	ExpectVisibilityWarnings(*this);
	FScopedTestMount Mount;
	const FScopedHiddenFolder Hidden(HiddenFolder);

	const TStrongObjectPtr<UIKRetargetEvaluationSubsystem> Evaluation = MakeEvaluation();
	FAlignableRetargeter Fixture;
	UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	if (!TestNotNull(TEXT("Retargeter"), Retargeter) || !Retargeter)
	{
		return false;
	}

	TStrongObjectPtr<UAnimSequence> Sequence(MakeSequence(Fixture.Source.Skeleton.Get()));
	if (!TestTrue(TEXT("The sequence is moved into the hidden folder"), MoveIntoFolder(Sequence.Get(), HiddenFolder)))
	{
		return false;
	}
	const int32 RetargeterVersion = Retargeter->GetVersion();
	FAnimPose Result;
	const FString Raised = CaptureScriptErrors([&]() { Result = Evaluation->RetargetFrame(Retargeter, Sequence.Get(), 0, {}); });
	TestTrue(TEXT("RetargetFrame of a hidden sequence raises a script error naming the function and the sequence"), IsHiddenRefusal(Raised, TEXT("RetargetFrame"), Sequence->GetPathName()));
	TestFalse(TEXT("RetargetFrame of a hidden sequence returns an empty pose"), UAnimPoseExtensions::IsValid(Result));
	TestEqual(TEXT("RetargetFrame of a hidden sequence does not touch the retargeter"), Retargeter->GetVersion(), RetargeterVersion);
	TestTrue(TEXT("The hidden sequence keeps its skeleton"), Sequence->GetSkeleton() == Fixture.Source.Skeleton.Get());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigFolderVisibilityRetargetFramesTest, "Animation.IKRig.Scripting.FolderVisibility.RetargetFramesRefusesHiddenIKRig", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRigFolderVisibilityRetargetFramesTest, "Animation.IKRig.Scripting.FolderVisibility.RetargetFramesRefusesHiddenIKRig", TEXT("[Retargeting]"))

bool FIKRigFolderVisibilityRetargetFramesTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::FolderVisibility;
	ExpectVisibilityWarnings(*this);
	FScopedTestMount Mount;
	const FScopedHiddenFolder Hidden(HiddenFolder);

	const TStrongObjectPtr<UIKRetargetEvaluationSubsystem> Evaluation = MakeEvaluation();
	FAlignableRetargeter Fixture;
	UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	UIKRigDefinition* SourceIKRig = Fixture.Source.IKRig.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller) || !Fixture.Controller || !TestNotNull(TEXT("Retargeter"), Retargeter) || !Retargeter
		|| !TestNotNull(TEXT("Source IK Rig"), SourceIKRig) || !SourceIKRig)
	{
		return false;
	}

	// the retargeter's source IK Rig is in the hidden folder (set again after the move, so the retargeter references it there)
	if (!TestTrue(TEXT("The source IK Rig is moved into the hidden folder"), MoveIntoFolder(SourceIKRig, HiddenFolder)))
	{
		return false;
	}
	Fixture.Controller->SetIKRig(ERetargetSourceOrTarget::Source, SourceIKRig);
	TestTrue(TEXT("The retargeter uses the hidden IK Rig"), Fixture.Controller->GetIKRig(ERetargetSourceOrTarget::Source) == SourceIKRig);

	TStrongObjectPtr<UAnimSequence> Sequence(MakeSequence(Fixture.Source.Skeleton.Get()));
	const int32 RetargeterVersion = Retargeter->GetVersion();
	TArray<FAnimPose> Result;
	const FString Raised = CaptureScriptErrors([&]() { Result = Evaluation->RetargetFrames(Retargeter, Sequence.Get(), 0, -1, {}, Fixture.Source.Mesh.Get(), Fixture.Target.Mesh.Get()); });
	TestTrue(TEXT("RetargetFrames with a hidden IK Rig raises a script error naming the function and the IK Rig"), IsHiddenRefusal(Raised, TEXT("RetargetFrames"), SourceIKRig->GetPathName()));
	TestEqual(TEXT("RetargetFrames with a hidden IK Rig returns no poses"), Result.Num(), 0);
	TestEqual(TEXT("RetargetFrames with a hidden IK Rig does not touch the retargeter"), Retargeter->GetVersion(), RetargeterVersion);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigFolderVisibilitySolveIKRigTest, "Animation.IKRig.Scripting.FolderVisibility.SolveIKRigRefusesHiddenIKRig", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRigFolderVisibilitySolveIKRigTest, "Animation.IKRig.Scripting.FolderVisibility.SolveIKRigRefusesHiddenIKRig", TEXT("[Retargeting]"))

bool FIKRigFolderVisibilitySolveIKRigTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::FolderVisibility;
	ExpectVisibilityWarnings(*this);
	FScopedTestMount Mount;
	const FScopedHiddenFolder Hidden(HiddenFolder);

	const TStrongObjectPtr<UIKRetargetEvaluationSubsystem> Evaluation = MakeEvaluation();
	FTestCharacter Character;
	UIKRigDefinition* IKRig = Character.IKRig.Get();
	if (!TestNotNull(TEXT("IK Rig"), IKRig) || !IKRig || !TestTrue(TEXT("The IK Rig is moved into the hidden folder"), MoveIntoFolder(IKRig, HiddenFolder)))
	{
		return false;
	}

	FAnimPose Result;
	const FString Raised = CaptureScriptErrors([&]() { Result = Evaluation->SolveIKRig(IKRig, FAnimPose(), {}, Character.Mesh.Get(), FTransform::Identity); });
	TestTrue(TEXT("SolveIKRig with a hidden IK Rig raises a script error naming the function and the IK Rig"), IsHiddenRefusal(Raised, TEXT("SolveIKRig"), IKRig->GetPathName()));
	TestFalse(TEXT("SolveIKRig with a hidden IK Rig returns an empty pose"), UAnimPoseExtensions::IsValid(Result));
	TestTrue(TEXT("The hidden IK Rig keeps its mesh"), IKRig->GetPreviewMesh() == Character.Mesh.Get());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigFolderVisibilityAutoGenerateTest, "Animation.IKRig.Scripting.FolderVisibility.AutoGenerateRefusesHiddenMesh", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRigFolderVisibilityAutoGenerateTest, "Animation.IKRig.Scripting.FolderVisibility.AutoGenerateRefusesHiddenMesh", TEXT("[Retargeting]"))

bool FIKRigFolderVisibilityAutoGenerateTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::FolderVisibility;
	ExpectVisibilityWarnings(*this);
	FScopedTestMount Mount;
	const FScopedHiddenFolder Hidden(HiddenFolder);

	// the source mesh is in the hidden folder; the assets to set up are new and empty
	FTestCharacter Source;
	FTestCharacter Target;
	USkeletalMesh* HiddenMesh = Source.Mesh.Get();
	if (!TestNotNull(TEXT("Source mesh"), HiddenMesh) || !HiddenMesh || !TestTrue(TEXT("The source mesh is moved into the hidden folder"), MoveIntoFolder(HiddenMesh, HiddenFolder)))
	{
		return false;
	}
	TStrongObjectPtr<UIKRigDefinition> SourceIKRig(NewObject<UIKRigDefinition>(GetTransientPackage(), NAME_None, RF_Transient));
	TStrongObjectPtr<UIKRigDefinition> TargetIKRig(NewObject<UIKRigDefinition>(GetTransientPackage(), NAME_None, RF_Transient));
	TStrongObjectPtr<UIKRetargeter> Retargeter(NewObject<UIKRetargeter>(GetTransientPackage(), NAME_None, RF_Transient));
	const UIKRetargeterController* Controller = UIKRetargeterController::GetController(Retargeter.Get());
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller)
	{
		return false;
	}
	const int32 RetargeterVersion = Retargeter->GetVersion();

	FIKRetargetAutoGeneratedAssets Result;
	const FString Raised = CaptureScriptErrors([&]()
	{
		Result = UIKRetargetBatchOperation::AutoGenerateRetargetAssets(HiddenMesh, Target.Mesh.Get(), SourceIKRig.Get(), TargetIKRig.Get(), Retargeter.Get());
	});
	TestTrue(TEXT("AutoGenerateRetargetAssets with a hidden mesh raises a script error naming the function and the mesh"),
		IsHiddenRefusal(Raised, TEXT("AutoGenerateRetargetAssets"), HiddenMesh->GetPathName()));
	TestNull(TEXT("AutoGenerateRetargetAssets with a hidden mesh returns no retargeter"), Result.Retargeter.Get());

	// nothing was set up
	TestNull(TEXT("The source IK Rig gets no mesh"), SourceIKRig->GetPreviewMesh());
	TestNull(TEXT("The target IK Rig gets no mesh"), TargetIKRig->GetPreviewMesh());
	TestTrue(TEXT("The source IK Rig gets no chains"), SourceIKRig->GetRetargetChains().IsEmpty());
	TestTrue(TEXT("The target IK Rig gets no chains"), TargetIKRig->GetRetargetChains().IsEmpty());
	TestNull(TEXT("The retargeter gets no source IK Rig"), Controller->GetIKRig(ERetargetSourceOrTarget::Source));
	TestEqual(TEXT("The retargeter gets no ops"), Controller->GetNumRetargetOps(), 0);
	TestEqual(TEXT("The retargeter is not touched"), Retargeter->GetVersion(), RetargeterVersion);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigFolderVisibilityVisibleAssetsTest, "Animation.IKRig.Scripting.FolderVisibility.VisibleAssetsStillWork", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRigFolderVisibilityVisibleAssetsTest, "Animation.IKRig.Scripting.FolderVisibility.VisibleAssetsStillWork", TEXT("[Retargeting]"))

bool FIKRigFolderVisibilityVisibleAssetsTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::FolderVisibility;
	ExpectVisibilityWarnings(*this);
	FScopedTestMount Mount;

	// another folder of the mount is hidden, as in a project that restricts some folders; the assets in a visible folder behave as they always have
	const FScopedHiddenFolder Hidden(HiddenFolder);
	if (!TestFalse(TEXT("The hidden folder is not visible"), IsFolderVisible(HiddenFolder)) || !TestTrue(TEXT("The other folder is visible"), IsFolderVisible(VisibleFolder)))
	{
		return false;
	}

	FAlignableRetargeter Fixture;
	UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	UIKRigDefinition* SourceIKRig = Fixture.Source.IKRig.Get();
	USkeletalMesh* SourceMesh = Fixture.Source.Mesh.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller) || !Fixture.Controller || !TestNotNull(TEXT("Retargeter"), Retargeter) || !Retargeter
		|| !TestNotNull(TEXT("Source IK Rig"), SourceIKRig) || !SourceIKRig || !TestNotNull(TEXT("Source mesh"), SourceMesh) || !SourceMesh)
	{
		return false;
	}

	// the retargeter, the source IK Rig, the source mesh and a sequence, all in the visible folder
	TStrongObjectPtr<UAnimSequence> Sequence(MakeSequence(Fixture.Source.Skeleton.Get()));
	if (!TestTrue(TEXT("The assets are moved into the visible folder"), MoveIntoFolder(Sequence.Get(), VisibleFolder) && MoveIntoFolder(SourceMesh, VisibleFolder)
		&& MoveIntoFolder(SourceIKRig, VisibleFolder) && MoveIntoFolder(Retargeter, VisibleFolder)))
	{
		return false;
	}
	// set again after the move, so the IK Rig and the retargeter reference them where they are now
	if (!TestNotNull(TEXT("Source IK Rig controller"), Fixture.Source.RigController) || !Fixture.Source.RigController
		|| !TestTrue(TEXT("The source IK Rig takes the moved mesh"), Fixture.Source.RigController->SetSkeletalMesh(SourceMesh)))
	{
		return false;
	}
	Fixture.Controller->SetIKRig(ERetargetSourceOrTarget::Source, SourceIKRig);
	const FScopedRunnableTargetMesh RunnableTarget(Fixture.Target.Mesh.Get());

	// the batch, with both functions
	TArray<UObject*> Copies;
	ON_SCOPE_EXIT
	{
		for (UObject* Copy : Copies)
		{
			ReleaseCopy(Copy);
		}
	};
	{
		const FIKRetargetBatchOperationInputs Inputs = MakeVisibilityBatchInputs(Fixture, { FAssetData(Sequence.Get()) }, TEXT("IKRigVisibleResults_"));
		TArray<FIKRetargetBatchAssetResult> Results;
		const FString Raised = CaptureScriptErrors([&]() { Results = UIKRetargetBatchOperation::RunBatchRetargetWithResults(Inputs); });
		TestRaisedNothing(*this, TEXT("RunBatchRetargetWithResults of visible assets raises nothing"), Raised);
		if (TestEqual(TEXT("RunBatchRetargetWithResults of visible assets has one result"), Results.Num(), 1))
		{
			TestEqual(TEXT("RunBatchRetargetWithResults of visible assets retargets the sequence"), Results[0].Status, EIKRetargetBatchAssetStatus::Retargeted);
			Copies.Add(Results[0].RetargetedAsset.FastGetAsset());
		}
	}
	{
		const FIKRetargetBatchOperationInputs Inputs = MakeVisibilityBatchInputs(Fixture, { FAssetData(Sequence.Get()) }, TEXT("IKRigVisible_"));
		TArray<FAssetData> NewAssets;
		const FString Raised = CaptureScriptErrors([&]() { NewAssets = UIKRetargetBatchOperation::RunBatchRetarget(Inputs); });
		TestRaisedNothing(*this, TEXT("RunBatchRetarget of visible assets raises nothing"), Raised);
		if (TestEqual(TEXT("RunBatchRetarget of visible assets creates one copy"), NewAssets.Num(), 1))
		{
			const UAnimSequence* Copy = Cast<UAnimSequence>(NewAssets[0].FastGetAsset());
			if (TestNotNull(TEXT("The copy is loaded"), Copy) && Copy)
			{
				TestTrue(TEXT("The copy is on the target skeleton"), Copy->GetSkeleton() == Fixture.Target.Skeleton.Get());
			}
			Copies.Add(NewAssets[0].FastGetAsset());
		}
	}

	// the evaluation functions, with the meshes passed in and with the IK Rigs' preview meshes
	const TStrongObjectPtr<UIKRetargetEvaluationSubsystem> Evaluation = MakeEvaluation();
	{
		FAnimPose Pose;
		FString Raised = CaptureScriptErrors([&]() { Pose = Evaluation->RetargetPose(Retargeter, MakeReferencePose(Fixture.Source.Skeleton.Get()), {}, SourceMesh, Fixture.Target.Mesh.Get()); });
		TestRaisedNothing(*this, TEXT("RetargetPose of visible assets raises nothing"), Raised);
		TestTrue(TEXT("RetargetPose of visible assets returns a pose"), UAnimPoseExtensions::IsValid(Pose));

		Raised = CaptureScriptErrors([&]() { Pose = Evaluation->RetargetFrame(Retargeter, Sequence.Get(), 0, {}); });
		TestRaisedNothing(*this, TEXT("RetargetFrame of visible assets raises nothing"), Raised);
		TestTrue(TEXT("RetargetFrame of visible assets returns a pose"), UAnimPoseExtensions::IsValid(Pose));

		TArray<FAnimPose> Poses;
		Raised = CaptureScriptErrors([&]() { Poses = Evaluation->RetargetFrames(Retargeter, Sequence.Get(), 0, -1, {}); });
		TestRaisedNothing(*this, TEXT("RetargetFrames of visible assets raises nothing"), Raised);
		TestEqual(TEXT("RetargetFrames of visible assets returns a pose for each frame"), Poses.Num(), Sequence->GetNumberOfSampledKeys());

		Raised = CaptureScriptErrors([&]() { Pose = Evaluation->SolveIKRig(SourceIKRig, FAnimPose(), {}, nullptr, FTransform::Identity); });
		TestRaisedNothing(*this, TEXT("SolveIKRig of a visible IK Rig raises nothing"), Raised);
		TestTrue(TEXT("SolveIKRig of a visible IK Rig returns a pose"), UAnimPoseExtensions::IsValid(Pose));
	}

	// AutoGenerateRetargetAssets is not refused for visible meshes (these test meshes may still not fit a characterization template)
	{
		FTestCharacter Target;
		TStrongObjectPtr<UIKRigDefinition> NewSourceIKRig(NewObject<UIKRigDefinition>(GetTransientPackage(), NAME_None, RF_Transient));
		TStrongObjectPtr<UIKRigDefinition> NewTargetIKRig(NewObject<UIKRigDefinition>(GetTransientPackage(), NAME_None, RF_Transient));
		TStrongObjectPtr<UIKRetargeter> NewRetargeter(NewObject<UIKRetargeter>(GetTransientPackage(), NAME_None, RF_Transient));
		const FString Raised = CaptureScriptErrors([&]()
		{
			UIKRetargetBatchOperation::AutoGenerateRetargetAssets(SourceMesh, Target.Mesh.Get(), NewSourceIKRig.Get(), NewTargetIKRig.Get(), NewRetargeter.Get());
		});
		TestFalse(TEXT("AutoGenerateRetargetAssets of visible meshes does not refuse them as hidden"), Raised.Contains(TEXT("not available")));
	}

	return true;
}

PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS

#endif // WITH_DEV_AUTOMATION_TESTS
