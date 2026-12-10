// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimSequence.h"
#include "Animation/PoseAsset.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "ContentBrowserDataSubsystem.h"
#include "IContentBrowserDataModule.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "ReferenceSkeleton.h"
#include "UObject/Package.h"

#include "RetargetEditor/IKRetargeterController.h"
#include "Retargeter/IKRetargeter.h"

#include "IKRigScriptingTestUtils.h"

// These tests cover the retargeter controller functions that import a retarget pose from a Pose Asset or a frame of an animation
// sequence and export one to a Pose Asset. The retargeters are built in memory, and the exported Pose Assets are created under /Game in
// memory (an export refuses /Temp, which is not a root assets can be saved under) and released at the end; nothing is saved.

namespace UE::IKRigEditor::Tests
{
	// Raised errors, registered as expected so the tests also pass where log warnings are errors.
	// The patterns also apply to the text of a failed assertion, so do not quote a raised message in one (see TestRaisedNothing).
	inline void ExpectRetargetPoseIOWarnings(FAutomationTestBase& Test)
	{
		static const TCHAR* const Warnings[] = { TEXT("ImportRetargetPoseFromPoseAsset: "), TEXT("ImportRetargetPoseFromAnimSequence: "),
			TEXT("ExportRetargetPoseToPoseAsset: ") };
		for (const TCHAR* Warning : Warnings)
		{
			Test.AddExpectedMessagePlain(Warning, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		}
	}

	// Two retargeters between the same two test characters, in a package and transactional, so a pose exported from one can be imported
	// into the other and an import can be undone.
	struct FPoseIORetargeters
	{
		FTestCharacter Source;
		FTestCharacter Target;
		TStrongObjectPtr<UIKRetargeter> RetargeterA;
		TStrongObjectPtr<UIKRetargeter> RetargeterB;
		UIKRetargeterController* ControllerA = nullptr;
		UIKRetargeterController* ControllerB = nullptr;

		FPoseIORetargeters()
		{
			UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/IKRigPoseIOTest_%s"), *FGuid::NewGuid().ToString()));
			RetargeterA.Reset(NewObject<UIKRetargeter>(Package, TEXT("RTG_A"), RF_Public | RF_Transactional));
			RetargeterB.Reset(NewObject<UIKRetargeter>(Package, TEXT("RTG_B"), RF_Public | RF_Transactional));
			ControllerA = UIKRetargeterController::GetController(RetargeterA.Get());
			ControllerB = UIKRetargeterController::GetController(RetargeterB.Get());
			for (UIKRetargeterController* Controller : { ControllerA, ControllerB })
			{
				if (Controller)
				{
					Controller->SetIKRig(ERetargetSourceOrTarget::Source, Source.IKRig.Get());
					Controller->SetIKRig(ERetargetSourceOrTarget::Target, Target.IKRig.Get());
				}
			}
		}
	};

	// a path for an exported Pose Asset that does not exist yet; the asset is only ever in memory and is released by the test
	inline FString MakeTempPoseAssetPath(const TCHAR* Name)
	{
		return FString::Printf(TEXT("/Game/IKRigPoseIOTests_%s/%s"), *FGuid::NewGuid().ToString(), Name);
	}

	// lets an exported Pose Asset and its package go away with the test, clean, so the editor never offers to save them
	inline void ReleasePoseAsset(UPoseAsset* PoseAsset)
	{
		if (PoseAsset)
		{
			UPackage* Package = PoseAsset->GetPackage();
			FAssetRegistryModule::AssetDeleted(PoseAsset);
			PoseAsset->ClearFlags(RF_Standalone | RF_Public);
			PoseAsset->MarkAsGarbage();
			if (Package)
			{
				Package->SetDirtyFlag(false);
				Package->MarkAsGarbage();
			}
		}
	}

	// an animation of the test character: at rest on every frame but the last, where the spine is bent 90 degrees about X and the pelvis is 10 cm
	// higher and turned 20 degrees about Z
	inline UAnimSequence* MakeBendSequence(USkeleton* Skeleton, const int32 NumKeys)
	{
		UAnimSequence* Sequence = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		Sequence->SetSkeleton(Skeleton);

		TArray<FVector3f> PelvisPositions;
		TArray<FVector3f> SpinePositions;
		TArray<FQuat4f> PelvisRotations;
		TArray<FQuat4f> SpineRotations;
		TArray<FVector3f> Scales;
		for (int32 Key = 0; Key < NumKeys; ++Key)
		{
			const bool bLast = Key == NumKeys - 1;
			PelvisPositions.Add(FVector3f(0.0f, 0.0f, bLast ? 110.0f : 100.0f));
			SpinePositions.Add(FVector3f(0.0f, 0.0f, 20.0f));
			PelvisRotations.Add(bLast ? FQuat4f(FVector3f::ZAxisVector, FMath::DegreesToRadians(20.0f)) : FQuat4f::Identity);
			SpineRotations.Add(bLast ? FQuat4f(FVector3f::XAxisVector, UE_HALF_PI) : FQuat4f::Identity);
			Scales.Add(FVector3f::OneVector);
		}

		IAnimationDataController& DataController = Sequence->GetController();
		DataController.OpenBracket(NSLOCTEXT("IKRigScriptingTests", "MakeBendSequence", "Create sequence"), false);
		DataController.InitializeModel();
		DataController.SetFrameRate(FFrameRate(30, 1), false);
		DataController.SetNumberOfFrames(NumKeys - 1, false);
		DataController.AddBoneCurve(TEXT("Pelvis"), false);
		DataController.SetBoneTrackKeys(TEXT("Pelvis"), PelvisPositions, PelvisRotations, Scales, false);
		DataController.AddBoneCurve(TEXT("Spine"), false);
		DataController.SetBoneTrackKeys(TEXT("Spine"), SpinePositions, SpineRotations, Scales, false);
		DataController.NotifyPopulated();
		DataController.CloseBracket(false);
		return Sequence;
	}

	// A character like FTestCharacter whose reference pose has rotated bones and a scaled root, so an offset applied in the wrong order
	// (Offset * Ref instead of Ref * Offset) or a dropped scale shows. Same bone names: Root, Pelvis, Spine, Head, Thigh, Foot.
	struct FRotatedCharacter
	{
		TStrongObjectPtr<USkeleton> Skeleton;
		TStrongObjectPtr<USkeletalMesh> Mesh;
		TStrongObjectPtr<UIKRigDefinition> IKRig;
		UIKRigController* RigController = nullptr;

		FRotatedCharacter()
		{
			Skeleton.Reset(NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Transient));
			Mesh.Reset(NewObject<USkeletalMesh>(GetTransientPackage(), NAME_None, RF_Transient));
			{
				const FQuat Turned(FVector::ZAxisVector, FMath::DegreesToRadians(40.0));
				const FQuat Tilted(FVector::YAxisVector, FMath::DegreesToRadians(-25.0));
				FReferenceSkeletonModifier Modifier(Mesh->GetRefSkeleton(), Skeleton.Get());
				Modifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform(FQuat::Identity, FVector::ZeroVector, FVector(1.5)));
				Modifier.Add(FMeshBoneInfo(TEXT("Pelvis"), TEXT("Pelvis"), 0), FTransform(Turned, FVector(0.0, 0.0, 100.0)));
				Modifier.Add(FMeshBoneInfo(TEXT("Spine"), TEXT("Spine"), 1), FTransform(Tilted, FVector(0.0, 0.0, 20.0)));
				Modifier.Add(FMeshBoneInfo(TEXT("Head"), TEXT("Head"), 2), FTransform(Turned, FVector(0.0, 0.0, 40.0)));
				Modifier.Add(FMeshBoneInfo(TEXT("Thigh"), TEXT("Thigh"), 1), FTransform(Tilted, FVector(0.0, 10.0, -5.0)));
				Modifier.Add(FMeshBoneInfo(TEXT("Foot"), TEXT("Foot"), 4), FTransform(FVector(0.0, 0.0, -95.0)));
			}
			Mesh->SetSkeleton(Skeleton.Get());
			Skeleton->MergeAllBonesToBoneTree(Mesh.Get(), false);

			IKRig.Reset(NewObject<UIKRigDefinition>(GetTransientPackage(), NAME_None, RF_Transient));
			RigController = UIKRigController::GetController(IKRig.Get());
			if (RigController)
			{
				RigController->SetSkeletalMesh(Mesh.Get());
				RigController->SetRetargetRoot(TEXT("Pelvis"));
			}
		}
	};

	// the angle in degrees between a bone's rotation offset in a pose and the expected one (a bone with no offset has the identity)
	inline double OffsetError(const TMap<FName, FQuat>& Offsets, const FName Bone, const FQuat& Expected)
	{
		const FQuat* Offset = Offsets.Find(Bone);
		return FMath::RadiansToDegrees((Offset ? *Offset : FQuat::Identity).AngularDistance(Expected));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetPoseExportImportTest, "Animation.IKRig.Scripting.RetargetPoseIO.ExportThenImportGivesTheSamePose", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRetargetPoseExportImportTest, "Animation.IKRig.Scripting.RetargetPoseIO.ExportThenImportGivesTheSamePose", TEXT("[Retargeting]"))

bool FIKRetargetPoseExportImportTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRetargetPoseIOWarnings(*this);

	FPoseIORetargeters Fixture;
	if (!TestNotNull(TEXT("Retargeter controllers"), Fixture.ControllerA) || !TestNotNull(TEXT("Retargeter controllers"), Fixture.ControllerB))
	{
		return false;
	}

	// a target pose with two bone rotations and a pelvis offset
	const ERetargetSourceOrTarget Target = ERetargetSourceOrTarget::Target;
	const FQuat SpineOffset(FVector::XAxisVector, FMath::DegreesToRadians(30.0));
	const FQuat ThighOffset(FVector::YAxisVector, FMath::DegreesToRadians(-20.0));
	const FName Bent = Fixture.ControllerA->CreateRetargetPose(TEXT("Bent"), Target);
	Fixture.ControllerA->SetRotationOffsetForRetargetPoseBone(TEXT("Spine"), SpineOffset, Target);
	Fixture.ControllerA->SetRotationOffsetForRetargetPoseBone(TEXT("Thigh"), ThighOffset, Target);
	Fixture.ControllerA->SetRootOffsetInRetargetPose(FVector(0.0, 0.0, 5.0), Target);

	// export it
	UPoseAsset* PoseAsset = nullptr;
	ON_SCOPE_EXIT { ReleasePoseAsset(PoseAsset); };
	FString Raised = CaptureScriptErrors([&]() { PoseAsset = Fixture.ControllerA->ExportRetargetPoseToPoseAsset(Bent, Target, MakeTempPoseAssetPath(TEXT("PA_Bent"))); });
	TestRaisedNothing(*this, TEXT("ExportRetargetPoseToPoseAsset raises nothing"), Raised);
	if (!TestNotNull(TEXT("ExportRetargetPoseToPoseAsset returns the new Pose Asset"), PoseAsset))
	{
		return false;
	}
	TestTrue(TEXT("The Pose Asset uses the target skeleton"), PoseAsset->GetSkeleton() == Fixture.Target.Skeleton.Get());
	TestEqual(TEXT("The Pose Asset holds one pose"), PoseAsset->GetNumPoses(), 1);
	TestEqual(TEXT("The Pose Asset is named after the asset path"), PoseAsset->GetName(), FString(TEXT("PA_Bent")));

	// import it into the other retargeter
	const TArray<FName> PoseNames = PoseAsset->GetPoseFNames();
	FName Imported;
	Raised = CaptureScriptErrors([&]() { Imported = Fixture.ControllerB->ImportRetargetPoseFromPoseAsset(PoseAsset, PoseNames.IsEmpty() ? NAME_None : PoseNames[0], Target); });
	TestRaisedNothing(*this, TEXT("ImportRetargetPoseFromPoseAsset raises nothing"), Raised);
	TestEqual(TEXT("With no name given, the imported pose is named after the Pose Asset"), Imported, FName(TEXT("PA_Bent")));
	TestEqual(TEXT("The imported pose becomes the current pose"), Fixture.ControllerB->GetCurrentRetargetPoseName(Target), Imported);

	// same offsets back
	const TMap<FName, FQuat> Offsets = Fixture.ControllerB->GetRetargetPoseBoneRotationOffsets(Imported, Target);
	TestTrue(TEXT("The spine offset comes back"), OffsetError(Offsets, TEXT("Spine"), SpineOffset) < 0.01);
	TestTrue(TEXT("The thigh offset comes back"), OffsetError(Offsets, TEXT("Thigh"), ThighOffset) < 0.01);
	for (const TPair<FName, FQuat>& Offset : Offsets)
	{
		if (Offset.Key != TEXT("Spine") && Offset.Key != TEXT("Thigh"))
		{
			TestTrue(*FString::Printf(TEXT("No offset is added on %s"), *Offset.Key.ToString()), OffsetError(Offsets, Offset.Key, FQuat::Identity) < 0.01);
		}
	}
	TestTrue(TEXT("The pelvis offset comes back"), Fixture.ControllerB->GetRetargetPoseRootOffset(Imported, Target).Equals(FVector(0.0, 0.0, 5.0), 0.001));

	// a given name is used
	FName Named;
	CaptureScriptErrors([&]() { Named = Fixture.ControllerB->ImportRetargetPoseFromPoseAsset(PoseAsset, PoseNames.IsEmpty() ? NAME_None : PoseNames[0], Target, TEXT("FromScript")); });
	TestEqual(TEXT("A given name is used for the imported pose"), Named, FName(TEXT("FromScript")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetPoseImportSequenceTest, "Animation.IKRig.Scripting.RetargetPoseIO.ImportFromAnimSequenceFrame", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRetargetPoseImportSequenceTest, "Animation.IKRig.Scripting.RetargetPoseIO.ImportFromAnimSequenceFrame", TEXT("[Retargeting]"))

bool FIKRetargetPoseImportSequenceTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRetargetPoseIOWarnings(*this);

	FPoseIORetargeters Fixture;
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.ControllerA))
	{
		return false;
	}
	const ERetargetSourceOrTarget Target = ERetargetSourceOrTarget::Target;
	constexpr int32 NumKeys = 5;
	TStrongObjectPtr<UAnimSequence> Sequence(MakeBendSequence(Fixture.Target.Skeleton.Get(), NumKeys));

	// the last frame: bent spine, raised pelvis
	FName Last;
	FString Raised = CaptureScriptErrors([&]() { Last = Fixture.ControllerA->ImportRetargetPoseFromAnimSequence(Sequence.Get(), NumKeys - 1, Target); });
	TestRaisedNothing(*this, TEXT("ImportRetargetPoseFromAnimSequence raises nothing"), Raised);
	TestEqual(TEXT("With no name given, the imported pose is named ImportedRetargetPose"), Last, FName(TEXT("ImportedRetargetPose")));
	TestEqual(TEXT("The imported pose becomes the current pose"), Fixture.ControllerA->GetCurrentRetargetPoseName(Target), Last);
	const TMap<FName, FQuat> LastOffsets = Fixture.ControllerA->GetRetargetPoseBoneRotationOffsets(Last, Target);
	TestTrue(TEXT("The last frame gives the spine's 90 degree offset"), OffsetError(LastOffsets, TEXT("Spine"), FQuat(FVector::XAxisVector, UE_HALF_PI)) < 0.01);
	TestTrue(TEXT("The last frame gives the pelvis's 10 cm offset"), Fixture.ControllerA->GetRetargetPoseRootOffset(Last, Target).Equals(FVector(0.0, 0.0, 10.0), 0.001));
	TestTrue(TEXT("The last frame gives the pelvis's 20 degree turn"), OffsetError(LastOffsets, TEXT("Pelvis"), FQuat(FVector::ZAxisVector, FMath::DegreesToRadians(20.0))) < 0.01);

	// the first frame: the reference pose, so no offsets
	FName First;
	Raised = CaptureScriptErrors([&]() { First = Fixture.ControllerA->ImportRetargetPoseFromAnimSequence(Sequence.Get(), 0, Target, TEXT("AtRest")); });
	TestRaisedNothing(*this, TEXT("ImportRetargetPoseFromAnimSequence at frame 0 raises nothing"), Raised);
	TestEqual(TEXT("A given name is used for the imported pose"), First, FName(TEXT("AtRest")));
	const TMap<FName, FQuat> FirstOffsets = Fixture.ControllerA->GetRetargetPoseBoneRotationOffsets(First, Target);
	for (const TPair<FName, FQuat>& Offset : FirstOffsets)
	{
		TestTrue(*FString::Printf(TEXT("Frame 0 gives no offset on %s"), *Offset.Key.ToString()), OffsetError(FirstOffsets, Offset.Key, FQuat::Identity) < 0.01);
	}
	TestTrue(TEXT("Frame 0 gives no pelvis offset"), Fixture.ControllerA->GetRetargetPoseRootOffset(First, Target).IsNearlyZero(0.001));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetPoseImportUndoTest, "Animation.IKRig.Scripting.RetargetPoseIO.ImportIsOneUndoStep", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRetargetPoseImportUndoTest, "Animation.IKRig.Scripting.RetargetPoseIO.ImportIsOneUndoStep", TEXT("[Retargeting]"))

bool FIKRetargetPoseImportUndoTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRetargetPoseIOWarnings(*this);

	FPoseIORetargeters Fixture;
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.ControllerA) || !TestNotNull(TEXT("Editor"), GEditor))
	{
		return false;
	}
	const ERetargetSourceOrTarget Target = ERetargetSourceOrTarget::Target;
	TStrongObjectPtr<UAnimSequence> Sequence(MakeBendSequence(Fixture.Target.Skeleton.Get(), 3));
	const int32 NumPosesBefore = Fixture.ControllerA->GetRetargetPoses(Target).Num();
	const FName CurrentBefore = Fixture.ControllerA->GetCurrentRetargetPoseName(Target);

	const FName Imported = Fixture.ControllerA->ImportRetargetPoseFromAnimSequence(Sequence.Get(), 2, Target, TEXT("ToUndo"));
	TestEqual(TEXT("The import adds a pose"), Fixture.ControllerA->GetRetargetPoses(Target).Num(), NumPosesBefore + 1);

	GEditor->UndoTransaction();
	TestEqual(TEXT("One undo removes the imported pose"), Fixture.ControllerA->GetRetargetPoses(Target).Num(), NumPosesBefore);
	TestFalse(TEXT("The imported pose is gone after the undo"), Fixture.ControllerA->GetRetargetPoses(Target).Contains(Imported));
	TestEqual(TEXT("The undo restores the current pose"), Fixture.ControllerA->GetCurrentRetargetPoseName(Target), CurrentBefore);

	// a redo brings the imported pose back with its offsets, not empty
	GEditor->RedoTransaction();
	TestTrue(TEXT("A redo brings the imported pose back"), Fixture.ControllerA->GetRetargetPoses(Target).Contains(Imported));
	const TMap<FName, FQuat> Redone = Fixture.ControllerA->GetRetargetPoseBoneRotationOffsets(Imported, Target);
	TestTrue(TEXT("The redone pose has the spine offset"), OffsetError(Redone, TEXT("Spine"), FQuat(FVector::XAxisVector, UE_HALF_PI)) < 0.01);
	TestTrue(TEXT("The redone pose has the pelvis offset"), Fixture.ControllerA->GetRetargetPoseRootOffset(Imported, Target).Equals(FVector(0.0, 0.0, 10.0), 0.001));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetPoseIORefusalTest, "Animation.IKRig.Scripting.RetargetPoseIO.RefusalsRaiseAndChangeNothing", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRetargetPoseIORefusalTest, "Animation.IKRig.Scripting.RetargetPoseIO.RefusalsRaiseAndChangeNothing", TEXT("[Retargeting]"))

bool FIKRetargetPoseIORefusalTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRetargetPoseIOWarnings(*this);

	FPoseIORetargeters Fixture;
	UIKRetargeterController* Controller = Fixture.ControllerA;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}
	const ERetargetSourceOrTarget Source = ERetargetSourceOrTarget::Source;
	const ERetargetSourceOrTarget Target = ERetargetSourceOrTarget::Target;
	const int32 NumPosesBefore = Controller->GetRetargetPoses(Target).Num();

	// a Pose Asset and a sequence of the source character, whose skeleton the target's mesh is not compatible with
	UPoseAsset* SourcePoseAsset = Controller->ExportRetargetPoseToPoseAsset(Controller->GetCurrentRetargetPoseName(Source), Source, MakeTempPoseAssetPath(TEXT("PA_Source")));
	UPoseAsset* Taken = nullptr;
	ON_SCOPE_EXIT { ReleasePoseAsset(SourcePoseAsset); ReleasePoseAsset(Taken); };
	if (!TestNotNull(TEXT("A Pose Asset of the source character"), SourcePoseAsset))
	{
		return false;
	}
	const FName SourcePoseName = SourcePoseAsset->GetPoseFNames().IsEmpty() ? NAME_None : SourcePoseAsset->GetPoseFNames()[0];
	TStrongObjectPtr<UAnimSequence> SourceSequence(MakeBendSequence(Fixture.Source.Skeleton.Get(), 3));
	TStrongObjectPtr<UAnimSequence> TargetSequence(MakeBendSequence(Fixture.Target.Skeleton.Get(), 3));
	TStrongObjectPtr<UAnimSequence> NoFrames(NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient));
	NoFrames->SetSkeleton(Fixture.Target.Skeleton.Get());

	// a retargeter that never had IK Rigs or preview meshes (setting an IK Rig also stores its preview mesh, so clearing it is not enough),
	// and one with only a target preview mesh
	TStrongObjectPtr<UIKRetargeter> BareRetargeter(NewObject<UIKRetargeter>(GetTransientPackage(), NAME_None, RF_Transient));
	TStrongObjectPtr<UIKRetargeter> MeshOnlyRetargeter(NewObject<UIKRetargeter>(GetTransientPackage(), NAME_None, RF_Transient));
	UIKRetargeterController* Bare = UIKRetargeterController::GetController(BareRetargeter.Get());
	UIKRetargeterController* MeshOnly = UIKRetargeterController::GetController(MeshOnlyRetargeter.Get());
	if (!TestNotNull(TEXT("Bare retargeter controller"), Bare) || !TestNotNull(TEXT("Mesh only retargeter controller"), MeshOnly))
	{
		return false;
	}
	MeshOnly->SetPreviewMesh(Target, Fixture.Target.Mesh.Get());

	struct FImportCase
	{
		const TCHAR* What;
		UIKRetargeterController* Controller;
		TFunction<FName()> Call;
		const TCHAR* Function;
		const TCHAR* Reason;
	};
	const TCHAR* const FromPoseAsset = TEXT("ImportRetargetPoseFromPoseAsset");
	const TCHAR* const FromSequence = TEXT("ImportRetargetPoseFromAnimSequence");
	const TArray<FImportCase> ImportCases =
	{
		{ TEXT("No Pose Asset"), Controller, [&]() { return Controller->ImportRetargetPoseFromPoseAsset(nullptr, TEXT("Pose_0"), Target); }, FromPoseAsset, TEXT("No Pose Asset was given") },
		{ TEXT("A pose name the Pose Asset does not have"), Controller, [&]() { return Controller->ImportRetargetPoseFromPoseAsset(SourcePoseAsset, TEXT("NoSuchPose"), Source); }, FromPoseAsset, TEXT("has no pose named NoSuchPose") },
		{ TEXT("A Pose Asset of another skeleton"), Controller, [&]() { return Controller->ImportRetargetPoseFromPoseAsset(SourcePoseAsset, SourcePoseName, Target); }, FromPoseAsset, TEXT("not compatible") },
		{ TEXT("No preview mesh, for a Pose Asset"), Bare, [&]() { return Bare->ImportRetargetPoseFromPoseAsset(SourcePoseAsset, SourcePoseName, Target); }, FromPoseAsset, TEXT("no preview mesh") },
		{ TEXT("No IK Rig, for a Pose Asset"), MeshOnly, [&]() { return MeshOnly->ImportRetargetPoseFromPoseAsset(SourcePoseAsset, SourcePoseName, Target); }, FromPoseAsset, TEXT("no IK Rig") },
		{ TEXT("No sequence"), Controller, [&]() { return Controller->ImportRetargetPoseFromAnimSequence(nullptr, 0, Target); }, FromSequence, TEXT("No animation sequence was given") },
		{ TEXT("A sequence with no frames"), Controller, [&]() { return Controller->ImportRetargetPoseFromAnimSequence(NoFrames.Get(), 0, Target); }, FromSequence, TEXT("has no frames") },
		{ TEXT("Frame -1"), Controller, [&]() { return Controller->ImportRetargetPoseFromAnimSequence(TargetSequence.Get(), -1, Target); }, FromSequence, TEXT("has no frame -1") },
		{ TEXT("A frame past the last one"), Controller, [&]() { return Controller->ImportRetargetPoseFromAnimSequence(TargetSequence.Get(), 3, Target); }, FromSequence, TEXT("has no frame 3") },
		{ TEXT("A sequence of another skeleton"), Controller, [&]() { return Controller->ImportRetargetPoseFromAnimSequence(SourceSequence.Get(), 0, Target); }, FromSequence, TEXT("not compatible") },
		{ TEXT("No preview mesh, for a sequence"), Bare, [&]() { return Bare->ImportRetargetPoseFromAnimSequence(TargetSequence.Get(), 0, Target); }, FromSequence, TEXT("no preview mesh") },
	};
	for (const FImportCase& Case : ImportCases)
	{
		const int32 NumBefore = Case.Controller->GetRetargetPoses(Target).Num() + Case.Controller->GetRetargetPoses(Source).Num();
		FName Result = TEXT("NotCalled");
		const FString Raised = CaptureScriptErrors([&]() { Result = Case.Call(); });
		TestTrue(*FString::Printf(TEXT("%s: the import raises a script error naming the function"), Case.What), Raised.Contains(Case.Function));
		TestTrue(*FString::Printf(TEXT("%s: the script error gives that reason"), Case.What), Raised.Contains(Case.Reason));
		TestTrue(*FString::Printf(TEXT("%s: the import returns None"), Case.What), Result.IsNone());
		TestEqual(*FString::Printf(TEXT("%s: the import creates no pose"), Case.What), Case.Controller->GetRetargetPoses(Target).Num() + Case.Controller->GetRetargetPoses(Source).Num(), NumBefore);
	}
	TestEqual(TEXT("No refused import added a target pose"), Controller->GetRetargetPoses(Target).Num(), NumPosesBefore);

	// exports
	const TCHAR* const Export = TEXT("ExportRetargetPoseToPoseAsset");
	const FName CurrentTarget = Controller->GetCurrentRetargetPoseName(Target);
	const FString TakenPath = MakeTempPoseAssetPath(TEXT("PA_Taken"));
	Taken = Controller->ExportRetargetPoseToPoseAsset(CurrentTarget, Target, TakenPath);
	TestNotNull(TEXT("The first export to a path works"), Taken);
	struct FExportCase
	{
		const TCHAR* What;
		TFunction<UPoseAsset*()> Call;
		const TCHAR* Reason;
	};
	const FString UnusedPath = MakeTempPoseAssetPath(TEXT("PA_Unused"));
	const TArray<FExportCase> ExportCases =
	{
		{ TEXT("A retarget pose that does not exist"), [&]() { return Controller->ExportRetargetPoseToPoseAsset(TEXT("NoSuchPose"), Target, UnusedPath); }, TEXT("Retarget pose does not exist") },
		{ TEXT("A path that is not a long package path"), [&]() { return Controller->ExportRetargetPoseToPoseAsset(CurrentTarget, Target, TEXT("NotAPath")); }, TEXT("Not a valid asset path") },
		{ TEXT("A path under /Temp"), [&]() { return Controller->ExportRetargetPoseToPoseAsset(CurrentTarget, Target, TEXT("/Temp/PA_NotSaveable")); }, TEXT("Not a valid asset path") },
		{ TEXT("A path where an asset already exists"), [&]() { return Controller->ExportRetargetPoseToPoseAsset(CurrentTarget, Target, TakenPath); }, TEXT("already exists") },
		{ TEXT("No preview mesh"), [&]() { return Bare->ExportRetargetPoseToPoseAsset(Bare->GetCurrentRetargetPoseName(Target), Target, UnusedPath); }, TEXT("no preview mesh") },
	};
	for (const FExportCase& Case : ExportCases)
	{
		UPoseAsset* Result = nullptr;
		const FString Raised = CaptureScriptErrors([&]() { Result = Case.Call(); });
		TestTrue(*FString::Printf(TEXT("%s: the export raises a script error naming the function"), Case.What), Raised.Contains(Export));
		TestTrue(*FString::Printf(TEXT("%s: the script error gives that reason"), Case.What), Raised.Contains(Case.Reason));
		TestNull(*FString::Printf(TEXT("%s: the export returns None"), Case.What), Result);
	}
	TestNull(TEXT("No refused export created an asset"), FindObject<UPoseAsset>(nullptr, *(UnusedPath + TEXT(".PA_Unused"))));
	TestTrue(TEXT("The refused export left the existing asset in place"), FindObject<UPoseAsset>(nullptr, *(TakenPath + TEXT(".PA_Taken"))) == Taken);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetPoseExportPathsTest, "Animation.IKRig.Scripting.RetargetPoseIO.ExportChecksTheFolderAndTakesVirtualPaths", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRetargetPoseExportPathsTest, "Animation.IKRig.Scripting.RetargetPoseIO.ExportChecksTheFolderAndTakesVirtualPaths", TEXT("[Retargeting]"))

bool FIKRetargetPoseExportPathsTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRetargetPoseIOWarnings(*this);

	FPoseIORetargeters Fixture;
	UIKRetargeterController* Controller = Fixture.ControllerA;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}
	const ERetargetSourceOrTarget Target = ERetargetSourceOrTarget::Target;
	const FName CurrentTarget = Controller->GetCurrentRetargetPoseName(Target);
	UPoseAsset* Denied = nullptr;
	UPoseAsset* FromVirtualPath = nullptr;
	ON_SCOPE_EXIT { ReleasePoseAsset(Denied); ReleasePoseAsset(FromVirtualPath); };

	// a folder the project does not let anyone write to (as UEFN restricts folders) is refused, and nothing is created there
	const FString DeniedPath = MakeTempPoseAssetPath(TEXT("PA_Denied"));
	const FString DeniedFolder = FPackageName::GetLongPackagePath(DeniedPath);
	static const FName PermissionOwner = TEXT("IKRigScriptingRetargetPoseIOTests");
	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	AssetTools.GetWritableFolderPermissionList()->AddDenyListItem(PermissionOwner, DeniedFolder);
	FString Raised;
	{
		ON_SCOPE_EXIT { AssetTools.GetWritableFolderPermissionList()->RemoveDenyListItem(PermissionOwner, DeniedFolder); };
		Raised = CaptureScriptErrors([&]() { Denied = Controller->ExportRetargetPoseToPoseAsset(CurrentTarget, Target, DeniedPath); });
	}
	TestTrue(TEXT("An export to a folder that is not writable raises a script error naming the function"), Raised.Contains(TEXT("ExportRetargetPoseToPoseAsset")) && Raised.Contains(TEXT("not writable")));
	TestNull(TEXT("An export to a folder that is not writable returns None"), Denied);
	TestNull(TEXT("An export to a folder that is not writable creates no asset"), FindObject<UPoseAsset>(nullptr, *(DeniedPath + TEXT(".PA_Denied"))));

	// the virtual path the Content Browser shows for a folder is taken, and the asset is created at the package path it stands for
	const FString InternalPath = MakeTempPoseAssetPath(TEXT("PA_Virtual"));
	FString VirtualPath = InternalPath;
	if (UContentBrowserDataSubsystem* ContentBrowserData = IContentBrowserDataModule::Get().GetSubsystem())
	{
		TStringBuilder<256> VirtualFolder;
		ContentBrowserData->ConvertInternalPathToVirtual(FPackageName::GetLongPackagePath(InternalPath), VirtualFolder);
		if (VirtualFolder.Len() > 0)
		{
			VirtualPath = FString(VirtualFolder.ToView()) / TEXT("PA_Virtual");
		}
	}
	AddInfo(FString::Printf(TEXT("Exporting through %s, which stands for %s"), *VirtualPath, *InternalPath));
	Raised = CaptureScriptErrors([&]() { FromVirtualPath = Controller->ExportRetargetPoseToPoseAsset(CurrentTarget, Target, VirtualPath); });
	TestRaisedNothing(*this, TEXT("An export through a virtual path raises nothing"), Raised);
	TestTrue(TEXT("An export through a virtual path creates the asset at the package path it stands for"),
		FromVirtualPath && FromVirtualPath->GetPackage()->GetName() == InternalPath);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetPoseRotatedBonesTest, "Animation.IKRig.Scripting.RetargetPoseIO.RotatedAndScaledReferenceBones", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRetargetPoseRotatedBonesTest, "Animation.IKRig.Scripting.RetargetPoseIO.RotatedAndScaledReferenceBones", TEXT("[Retargeting]"))

bool FIKRetargetPoseRotatedBonesTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRetargetPoseIOWarnings(*this);

	// two retargeters whose target is a character with rotated reference bones and a scaled root
	FRotatedCharacter Character;
	TStrongObjectPtr<UIKRetargeter> RetargeterA(NewObject<UIKRetargeter>(GetTransientPackage(), NAME_None, RF_Transient));
	TStrongObjectPtr<UIKRetargeter> RetargeterB(NewObject<UIKRetargeter>(GetTransientPackage(), NAME_None, RF_Transient));
	UIKRetargeterController* ControllerA = UIKRetargeterController::GetController(RetargeterA.Get());
	UIKRetargeterController* ControllerB = UIKRetargeterController::GetController(RetargeterB.Get());
	if (!TestNotNull(TEXT("Retargeter controllers"), ControllerA) || !TestNotNull(TEXT("Retargeter controllers"), ControllerB))
	{
		return false;
	}
	const ERetargetSourceOrTarget Target = ERetargetSourceOrTarget::Target;
	ControllerA->SetIKRig(Target, Character.IKRig.Get());
	ControllerB->SetIKRig(Target, Character.IKRig.Get());

	// offsets that do not commute with the reference rotations
	const FQuat SpineOffset(FVector::XAxisVector, FMath::DegreesToRadians(35.0));
	const FQuat PelvisOffset(FVector::YAxisVector, FMath::DegreesToRadians(15.0));
	const FName Posed = ControllerA->CreateRetargetPose(TEXT("Posed"), Target);
	ControllerA->SetRotationOffsetForRetargetPoseBone(TEXT("Spine"), SpineOffset, Target);
	ControllerA->SetRotationOffsetForRetargetPoseBone(TEXT("Pelvis"), PelvisOffset, Target);
	ControllerA->SetRootOffsetInRetargetPose(FVector(0.0, 0.0, 6.0), Target);

	UPoseAsset* PoseAsset = nullptr;
	ON_SCOPE_EXIT { ReleasePoseAsset(PoseAsset); };
	PoseAsset = ControllerA->ExportRetargetPoseToPoseAsset(Posed, Target, MakeTempPoseAssetPath(TEXT("PA_Rotated")));
	if (!TestNotNull(TEXT("ExportRetargetPoseToPoseAsset returns the new Pose Asset"), PoseAsset) || !TestEqual(TEXT("One pose"), PoseAsset->GetNumPoses(), 1))
	{
		return false;
	}

	// the exported local rotation is the reference rotation followed by the offset, and the root keeps its scale
	TArray<FTransform> Exported;
	PoseAsset->GetFullPose(0, Exported);
	const TArray<FTransform>& RefPose = Character.Mesh->GetRefSkeleton().GetRefBonePose();
	const int32 SpineTrack = PoseAsset->GetTrackIndexByName(TEXT("Spine"));
	const int32 RootTrack = PoseAsset->GetTrackIndexByName(TEXT("Root"));
	if (TestTrue(TEXT("The Pose Asset has the Spine and Root tracks"), Exported.IsValidIndex(SpineTrack) && Exported.IsValidIndex(RootTrack)))
	{
		const FQuat Expected = RefPose[2].GetRotation() * SpineOffset;
		const FQuat WrongOrder = SpineOffset * RefPose[2].GetRotation();
		TestTrue(TEXT("The two orders differ for this character, so the check means something"), FMath::RadiansToDegrees(Expected.AngularDistance(WrongOrder)) > 1.0);
		TestTrue(TEXT("The exported spine rotation is the reference rotation followed by the offset"), FMath::RadiansToDegrees(Exported[SpineTrack].GetRotation().AngularDistance(Expected)) < 0.01);
		TestTrue(TEXT("The exported root keeps its 1.5 scale"), Exported[RootTrack].GetScale3D().Equals(FVector(1.5), 0.0001));
	}

	// and the import gives the same retarget pose back
	const TArray<FName> PoseNames = PoseAsset->GetPoseFNames();
	const FName Imported = ControllerB->ImportRetargetPoseFromPoseAsset(PoseAsset, PoseNames.IsEmpty() ? NAME_None : PoseNames[0], Target);
	const TMap<FName, FQuat> Offsets = ControllerB->GetRetargetPoseBoneRotationOffsets(Imported, Target);
	TestTrue(TEXT("The spine offset comes back on rotated reference bones"), OffsetError(Offsets, TEXT("Spine"), SpineOffset) < 0.01);
	TestTrue(TEXT("The pelvis offset comes back on rotated reference bones"), OffsetError(Offsets, TEXT("Pelvis"), PelvisOffset) < 0.01);
	TestTrue(TEXT("The pelvis translation comes back under a scaled root"), ControllerB->GetRetargetPoseRootOffset(Imported, Target).Equals(FVector(0.0, 0.0, 6.0), 0.001));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
