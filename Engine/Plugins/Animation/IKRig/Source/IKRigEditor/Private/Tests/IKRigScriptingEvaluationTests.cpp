// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimPose.h"
#include "Misc/AutomationTest.h"
#include "ObjectTools.h"
#include "UObject/StrongObjectPtr.h"

#include "Animation/AnimSequence.h"
#include "AssetRegistry/AssetData.h"
#include "RetargetEditor/IKRetargetBatchOperation.h"
#include "RetargetEditor/IKRetargetEvaluationSubsystem.h"
#include "RetargetEditor/IKRetargeterController.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/RetargetOps/CurveRemapOp.h"
#include "Retargeter/RetargetOps/FilterBoneOp.h"
#include "Rig/IKRigDefinition.h"
#include "Rig/Solvers/IKRigFullBodyIK.h"
#include "RigEditor/IKRigController.h"

#include "IKRigScriptingTestUtils.h"

// the evaluation functions are marked UE_EXPERIMENTAL, and these tests call them on purpose
// (after the includes: the macro comes from Core, and a file compiled without a precompiled header has nothing included before this point)
PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS

// These tests cover UIKRetargetEvaluationSubsystem: retargeting a single pose or frames of an animation, and solving an IK Rig on a pose
// with goals, from script. Each one builds its assets in memory; the one that compares with the batch retarget lets the batch write its
// output to a folder mounted only for the test, and deletes it.

namespace UE::IKRigEditor::Tests
{
	// Raised errors and the warnings logged next to them, registered as expected so the tests also pass where log warnings are errors.
	// The patterns also apply to the text of a failed assertion, so do not quote a raised message in one (see TestRaisedNothing).
	inline void ExpectEvaluationWarnings(FAutomationTestBase& Test)
	{
		static const TCHAR* const Warnings[] = { TEXT("RetargetPose: "), TEXT("RetargetFrame: "), TEXT("RetargetFrames: "), TEXT("SolveIKRig: ") };
		for (const TCHAR* Warning : Warnings)
		{
			Test.AddExpectedMessagePlain(Warning, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		}
	}

	inline TStrongObjectPtr<UIKRetargetEvaluationSubsystem> MakeEvaluationSubsystem()
	{
		// the functions keep no state, so a standalone instance behaves as the editor's one does
		return TStrongObjectPtr<UIKRetargetEvaluationSubsystem>(NewObject<UIKRetargetEvaluationSubsystem>(GetTransientPackage(), NAME_None, RF_Transient));
	}

	inline FVector BoneLocation(const FAnimPose& Pose, const TCHAR* BoneName)
	{
		return UAnimPoseExtensions::GetBonePose(Pose, BoneName, EAnimPoseSpaces::World).GetLocation();
	}

	inline FAnimPose ReferencePose(USkeleton* Skeleton)
	{
		FAnimPose Pose;
		UAnimPoseExtensions::GetReferencePose(Skeleton, Pose);
		return Pose;
	}

	// a mesh of only the root and the pelvis of the test character's skeleton
	inline USkeletalMesh* MakeRootAndPelvisMesh(USkeleton* Skeleton)
	{
		USkeletalMesh* Mesh = NewObject<USkeletalMesh>(GetTransientPackage(), NAME_None, RF_Transient);
		{
			FReferenceSkeletonModifier Modifier(Mesh->GetRefSkeleton(), Skeleton);
			Modifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
			Modifier.Add(FMeshBoneInfo(TEXT("Pelvis"), TEXT("Pelvis"), 0), FTransform(FVector(0.0, 0.0, 100.0)));
		}
		Mesh->SetSkeleton(Skeleton);
		return Mesh;
	}

	// adds a float curve to an animation with a key on every frame, its value rising by 0.1 a frame
	inline void AddCurveKeyedEveryFrame(UAnimSequence* Sequence, const FName CurveName)
	{
		IAnimationDataController& DataController = Sequence->GetController();
		DataController.OpenBracket(NSLOCTEXT("IKRigScriptingTests", "AddCurve", "Add curve"), false);
		const FAnimationCurveIdentifier CurveId(CurveName, ERawCurveTrackTypes::RCT_Float);
		DataController.AddCurve(CurveId, AACF_DefaultCurve, false);
		for (int32 Frame = 0; Frame < Sequence->GetNumberOfSampledKeys(); ++Frame)
		{
			DataController.SetCurveKey(CurveId, FRichCurveKey(static_cast<float>(Sequence->GetTimeAtFrame(Frame)), 0.1f * static_cast<float>(Frame)), false);
		}
		DataController.CloseBracket(false);
	}

	// the weight of a curve in a pose, or -1 if the pose does not have it
	inline float CurveWeight(const FAnimPose& Pose, const FName CurveName)
	{
		TArray<FName> CurveNames;
		UAnimPoseExtensions::GetCurveNames(Pose, CurveNames);
		return CurveNames.Contains(CurveName) ? UAnimPoseExtensions::GetCurveWeight(Pose, CurveName) : -1.0f;
	}

	// an animation of the test character whose spine snaps from straight to bent 90 degrees halfway through, so that a filter on the spine lags behind
	inline UAnimSequence* MakeSpineSnapSequence(USkeleton* Skeleton, const int32 NumKeys)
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
			PelvisPositions.Add(FVector3f(0.0f, 0.0f, 100.0f));
			SpinePositions.Add(FVector3f(0.0f, 0.0f, 20.0f));
			PelvisRotations.Add(FQuat4f::Identity);
			SpineRotations.Add(Key < NumKeys / 2 ? FQuat4f::Identity : FQuat4f(FVector3f::XAxisVector, UE_HALF_PI));
			Scales.Add(FVector3f::OneVector);
		}

		IAnimationDataController& DataController = Sequence->GetController();
		DataController.OpenBracket(NSLOCTEXT("IKRigScriptingTests", "MakeSpineSnapSequence", "Create sequence"), false);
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
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetEvaluationPoseTest, "Animation.IKRig.Scripting.Evaluation.RetargetPose", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargetEvaluationPoseTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectEvaluationWarnings(*this);

	const TStrongObjectPtr<UIKRetargetEvaluationSubsystem> Evaluation = MakeEvaluationSubsystem();
	FAlignableRetargeter Fixture;
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller))
	{
		return false;
	}

	// the source and target characters are the same, so the reference pose retargets to the reference pose
	const FAnimPose SourceRefPose = ReferencePose(Fixture.Source.Skeleton.Get());
	FAnimPose Result;
	FString Raised = CaptureScriptErrors([&]() { Result = Evaluation->RetargetPose(Fixture.Retargeter.Get(), SourceRefPose, {}); });
	TestRaisedNothing(*this, TEXT("Retargeting a pose raises nothing"), Raised);
	TestTrue(TEXT("The retargeted pose is valid"), UAnimPoseExtensions::IsValid(Result));
	TestTrue(TEXT("The pelvis stays where the target's reference pose has it"), BoneLocation(Result, TEXT("Pelvis")).Equals(FVector(0.0, 0.0, 100.0), 0.01));
	TestTrue(TEXT("The foot stays where the target's reference pose has it"), BoneLocation(Result, TEXT("Foot")).Equals(FVector(0.0, 10.0, 0.0), 0.01));

	// a bent spine on the source is copied by the FK chains op
	FAnimPose BentPose = SourceRefPose;
	const FQuat Bend(FVector::XAxisVector, FMath::DegreesToRadians(30.0));
	UAnimPoseExtensions::SetBonePose(BentPose, FTransform(Bend, FVector(0.0, 0.0, 20.0)), TEXT("Spine"), EAnimPoseSpaces::Local);
	Result = Evaluation->RetargetPose(Fixture.Retargeter.Get(), BentPose, {});
	const FQuat TargetSpine = UAnimPoseExtensions::GetBonePose(Result, TEXT("Spine"), EAnimPoseSpaces::Local).GetRotation();
	TestTrue(TEXT("The bent spine is retargeted"), TargetSpine.Equals(Bend, 0.001));
	TestFalse(TEXT("The head moves with the spine"), BoneLocation(Result, TEXT("Head")).Equals(FVector(0.0, 0.0, 160.0), 0.01));

	// the meshes can be passed in, and default to the IK Rigs' preview meshes as the batch retarget's do, not to the retargeter's own preview meshes
	Result = Evaluation->RetargetPose(Fixture.Retargeter.Get(), SourceRefPose, {}, Fixture.Source.Mesh.Get(), Fixture.Target.Mesh.Get());
	TestTrue(TEXT("Passing the meshes in gives a valid pose"), UAnimPoseExtensions::IsValid(Result));
	TStrongObjectPtr<USkeletalMesh> RootAndPelvis(MakeRootAndPelvisMesh(Fixture.Target.Skeleton.Get()));
	Fixture.Controller->SetPreviewMesh(ERetargetSourceOrTarget::Target, RootAndPelvis.Get());
	Result = Evaluation->RetargetPose(Fixture.Retargeter.Get(), SourceRefPose, {});
	TArray<FName> ResultBones;
	UAnimPoseExtensions::GetBoneNames(Result, ResultBones);
	TestTrue(TEXT("The retargeter's own target preview mesh is not used"), UAnimPoseExtensions::IsValid(Result) && ResultBones.Num() == 6);
	TestTrue(TEXT("The target IK Rig's mesh is used, with its head"), BoneLocation(Result, TEXT("Head")).Equals(FVector(0.0, 0.0, 160.0), 0.01));
	Fixture.Controller->SetPreviewMesh(ERetargetSourceOrTarget::Target, nullptr);

	// what cannot be retargeted raises a script error and returns an empty pose
	auto ExpectRefused = [&](const TCHAR* What, TFunction<FAnimPose()> Call, const TCHAR* Expected)
	{
		FAnimPose Refused;
		const FString RaisedText = CaptureScriptErrors([&]() { Refused = Call(); });
		TestFalse(*FString::Printf(TEXT("RetargetPose returns an empty pose for %s"), What), UAnimPoseExtensions::IsValid(Refused));
		TestTrue(*FString::Printf(TEXT("RetargetPose raises for %s"), What), RaisedText.Contains(TEXT("RetargetPose")) && RaisedText.Contains(Expected));
	};
	ExpectRefused(TEXT("no retargeter"), [&]() { return Evaluation->RetargetPose(nullptr, SourceRefPose, {}); }, TEXT("No IK Retargeter"));
	ExpectRefused(TEXT("an empty pose"), [&]() { return Evaluation->RetargetPose(Fixture.Retargeter.Get(), FAnimPose(), {}); }, TEXT("has no bone"));
	ExpectRefused(TEXT("an unknown override set"), [&]() { return Evaluation->RetargetPose(Fixture.Retargeter.Get(), SourceRefPose, { TEXT("NoSuchSet") }); }, TEXT("Override set does not exist"));

	FTestRetargeter NoOps;
	ExpectRefused(TEXT("a retargeter that would not run"), [&]() { return Evaluation->RetargetPose(NoOps.Retargeter.Get(), SourceRefPose, {}); }, TEXT("would not run"));

	TStrongObjectPtr<UIKRetargeter> NoMeshes(NewObject<UIKRetargeter>(GetTransientPackage(), NAME_None, RF_Transient));
	ExpectRefused(TEXT("no meshes"), [&]() { return Evaluation->RetargetPose(NoMeshes.Get(), SourceRefPose, {}); }, TEXT("no source skeletal mesh"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetEvaluationFrameTest, "Animation.IKRig.Scripting.Evaluation.RetargetFrame", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargetEvaluationFrameTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectEvaluationWarnings(*this);

	const TStrongObjectPtr<UIKRetargetEvaluationSubsystem> Evaluation = MakeEvaluationSubsystem();
	FAlignableRetargeter Fixture;
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller))
	{
		return false;
	}

	// a two-key animation that raises the pelvis from 100 to 101
	TStrongObjectPtr<UAnimSequence> Sequence(MakeSequence(Fixture.Source.Skeleton.Get()));
	const int32 NumFrames = Sequence->GetNumberOfSampledKeys();
	TestEqual(TEXT("The test animation has two frames"), NumFrames, 2);

	FAnimPose Frame0;
	FAnimPose Frame1;
	FString Raised = CaptureScriptErrors([&]()
	{
		Frame0 = Evaluation->RetargetFrame(Fixture.Retargeter.Get(), Sequence.Get(), 0, {});
		Frame1 = Evaluation->RetargetFrame(Fixture.Retargeter.Get(), Sequence.Get(), 1, {});
	});
	TestRaisedNothing(*this, TEXT("Retargeting frames raises nothing"), Raised);
	TestTrue(TEXT("Frame 0 is valid"), UAnimPoseExtensions::IsValid(Frame0));
	TestTrue(TEXT("The pelvis of frame 0 is at 100"), FMath::IsNearlyEqual(BoneLocation(Frame0, TEXT("Pelvis")).Z, 100.0, 0.01));
	TestTrue(TEXT("The pelvis of frame 1 is at 101"), FMath::IsNearlyEqual(BoneLocation(Frame1, TEXT("Pelvis")).Z, 101.0, 0.01));

	// with no ops that carry state, a frame is the same as retargeting the frame's source pose on its own
	FAnimPoseEvaluationOptions Options;
	Options.OptionalSkeletalMesh = Fixture.Source.Mesh.Get();
	Options.bExtractRootMotion = false;
	Options.bIncorporateRootMotionIntoPose = true;
	FAnimPose SourceFrame1;
	UAnimPoseExtensions::GetAnimPoseAtFrame(Sequence.Get(), 1, Options, SourceFrame1);
	const FAnimPose PoseOfFrame1 = Evaluation->RetargetPose(Fixture.Retargeter.Get(), SourceFrame1, {});
	for (const TCHAR* Bone : { TEXT("Pelvis"), TEXT("Head"), TEXT("Foot") })
	{
		TestTrue(*FString::Printf(TEXT("RetargetFrame and RetargetPose agree on %s"), Bone), BoneLocation(Frame1, Bone).Equals(BoneLocation(PoseOfFrame1, Bone), 0.01));
	}

	// what cannot be retargeted raises a script error and returns an empty pose
	for (const int32 BadFrame : { -1, NumFrames, 99 })
	{
		FAnimPose Refused;
		Raised = CaptureScriptErrors([&]() { Refused = Evaluation->RetargetFrame(Fixture.Retargeter.Get(), Sequence.Get(), BadFrame, {}); });
		TestFalse(*FString::Printf(TEXT("RetargetFrame returns an empty pose for frame %d"), BadFrame), UAnimPoseExtensions::IsValid(Refused));
		TestTrue(*FString::Printf(TEXT("RetargetFrame raises for frame %d"), BadFrame), Raised.Contains(TEXT("RetargetFrame")) && Raised.Contains(TEXT("is not in")));
	}

	FAnimPose Refused;
	Raised = CaptureScriptErrors([&]() { Refused = Evaluation->RetargetFrame(Fixture.Retargeter.Get(), nullptr, 0, {}); });
	TestTrue(TEXT("RetargetFrame raises for no animation"), Raised.Contains(TEXT("RetargetFrame")) && Raised.Contains(TEXT("No animation")));
	Raised = CaptureScriptErrors([&]() { Refused = Evaluation->RetargetFrame(Fixture.Retargeter.Get(), Sequence.Get(), 0, { TEXT("NoSuchSet") }); });
	TestTrue(TEXT("RetargetFrame raises for an unknown override set"), Raised.Contains(TEXT("RetargetFrame")) && Raised.Contains(TEXT("Override set does not exist")));
	TestFalse(TEXT("A refused frame is an empty pose"), UAnimPoseExtensions::IsValid(Refused));

	// an animation that has frames but no skeleton cannot be sampled, as the batch retarget refuses it
	TStrongObjectPtr<UAnimSequence> NoSkeleton(MakeSequence(Fixture.Source.Skeleton.Get()));
	NoSkeleton->SetSkeleton(nullptr);
	TestTrue(TEXT("The animation with no skeleton still has frames"), NoSkeleton->GetNumberOfSampledKeys() > 0 && !NoSkeleton->GetSkeleton());
	Raised = CaptureScriptErrors([&]() { Refused = Evaluation->RetargetFrame(Fixture.Retargeter.Get(), NoSkeleton.Get(), 0, {}); });
	TestTrue(TEXT("RetargetFrame raises for an animation with no skeleton"), Raised.Contains(TEXT("RetargetFrame")) && Raised.Contains(TEXT("has no skeleton")));
	TestFalse(TEXT("A frame of an animation with no skeleton is an empty pose"), UAnimPoseExtensions::IsValid(Refused));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetEvaluationFramesMatchBatchTest, "Animation.IKRig.Scripting.Evaluation.RetargetFramesMatchTheBatchRetarget", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargetEvaluationFramesMatchBatchTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectEvaluationWarnings(*this);

	const TStrongObjectPtr<UIKRetargetEvaluationSubsystem> Evaluation = MakeEvaluationSubsystem();
	FAlignableRetargeter Fixture;
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller))
	{
		return false;
	}

	// a filter on the spine carries its state from frame to frame, so a frame depends on the frames before it
	const int32 FilterOpIndex = Fixture.Controller->AddRetargetOp(FIKRetargetFilterBoneOp::StaticStruct());
	FIKRetargetFilterBoneOp* FilterOp = static_cast<FIKRetargetFilterBoneOp*>(Fixture.Controller->GetRetargetOpByIndex(FilterOpIndex));
	if (!TestNotNull(TEXT("A filter bone op was added"), FilterOp))
	{
		return false;
	}
	FFilterBoneData FilterSpine;
	FilterSpine.TargetBone.BoneName = TEXT("Spine");
	FilterOp->Settings.BonesToFilter.Add(FilterSpine);

	constexpr int32 NumFrames = 12;
	TStrongObjectPtr<UAnimSequence> Sequence(MakeSpineSnapSequence(Fixture.Source.Skeleton.Get(), NumFrames));
	TestEqual(TEXT("The test animation has twelve frames"), Sequence->GetNumberOfSampledKeys(), NumFrames);

	// the default op stack's Curve Remap op copies every source curve; also remap Speed to RemappedSpeed, so the curves go through an op
	const FName SpeedCurve(TEXT("Speed"));
	const FName RemappedCurve(TEXT("RemappedSpeed"));
	AddCurveKeyedEveryFrame(Sequence.Get(), SpeedCurve);
	FIKRetargetCurveRemapOp* CurveRemapOp = nullptr;
	for (int32 OpIndex = 0; OpIndex < Fixture.Controller->GetNumRetargetOps() && !CurveRemapOp; ++OpIndex)
	{
		FIKRetargetOpBase* Op = Fixture.Controller->GetRetargetOpByIndex(OpIndex);
		CurveRemapOp = Op && Op->GetType() == FIKRetargetCurveRemapOp::StaticStruct() ? static_cast<FIKRetargetCurveRemapOp*>(Op) : nullptr;
	}
	if (!TestNotNull(TEXT("The default op stack has a Curve Remap op"), CurveRemapOp) || !CurveRemapOp)
	{
		return false;
	}
	FCurveRemapPair RemapSpeed;
	RemapSpeed.SourceCurve = SpeedCurve;
	RemapSpeed.TargetCurve = RemappedCurve;
	CurveRemapOp->Settings.CurvesToRemap.Add(RemapSpeed);

	// all the frames in one call, a range of them, and one at a time
	TArray<FAnimPose> Frames;
	FString Raised = CaptureScriptErrors([&]() { Frames = Evaluation->RetargetFrames(Fixture.Retargeter.Get(), Sequence.Get(), 0, -1, {}); });
	TestRaisedNothing(*this, TEXT("Retargeting all the frames raises nothing"), Raised);
	if (!TestEqual(TEXT("RetargetFrames returns every frame"), Frames.Num(), NumFrames))
	{
		return false;
	}
	const TArray<FAnimPose> SomeFrames = Evaluation->RetargetFrames(Fixture.Retargeter.Get(), Sequence.Get(), 6, 8, {});
	TestEqual(TEXT("RetargetFrames returns the frames of a range"), SomeFrames.Num(), 3);
	for (int32 Index = 0; Index < SomeFrames.Num(); ++Index)
	{
		TestTrue(*FString::Printf(TEXT("Frame %d of a range is the same frame as in the whole animation"), 6 + Index),
			BoneLocation(SomeFrames[Index], TEXT("Head")).Equals(BoneLocation(Frames[6 + Index], TEXT("Head")), 0.001));
	}
	const FAnimPose Frame7 = Evaluation->RetargetFrame(Fixture.Retargeter.Get(), Sequence.Get(), 7, {});
	TestTrue(TEXT("RetargetFrame gives the same frame as RetargetFrames"), BoneLocation(Frame7, TEXT("Head")).Equals(BoneLocation(Frames[7], TEXT("Head")), 0.001));

	// the filter really carries state: after the snap, a frame is not what its source pose gives on its own
	FAnimPoseEvaluationOptions SourceOptions;
	SourceOptions.OptionalSkeletalMesh = Fixture.Source.Mesh.Get();
	SourceOptions.bExtractRootMotion = false;
	SourceOptions.bIncorporateRootMotionIntoPose = true;
	FAnimPose SourceFrame7;
	UAnimPoseExtensions::GetAnimPoseAtFrame(Sequence.Get(), 7, SourceOptions, SourceFrame7);
	const FAnimPose PoseOfFrame7 = Evaluation->RetargetPose(Fixture.Retargeter.Get(), SourceFrame7, {});
	TestTrue(TEXT("The filtered head lags behind the head of the same pose retargeted on its own"),
		FVector::Distance(BoneLocation(Frames[7], TEXT("Head")), BoneLocation(PoseOfFrame7, TEXT("Head"))) > 1.0);

	// a retargeted pose carries the source pose's curves, through the curve ops
	TestTrue(TEXT("RetargetPose copies the source curve"), FMath::IsNearlyEqual(CurveWeight(PoseOfFrame7, SpeedCurve), 0.7f, 0.001f));
	TestTrue(TEXT("RetargetPose remaps the source curve"), FMath::IsNearlyEqual(CurveWeight(PoseOfFrame7, RemappedCurve), 0.7f, 0.001f));

	// the batch retarget writes its copy into a folder that only exists for the test (and sets the target mesh as the copy's retarget source,
	// which it refuses with an ensure for a transient mesh, so the target mesh is not transient while it runs)
	FScopedTestMount Mount;
	Fixture.Target.Mesh->ClearFlags(RF_Transient);
	// what the batch retarget logs as it writes a copy of an animation with no curves
	AddExpectedMessagePlain(TEXT("No animation curves found for retargeting"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	AddExpectedMessagePlain(TEXT("EnsureDependenciesAreLoaded"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	FIKRetargetBatchOperationInputs Inputs;
	Inputs.AssetsToRetarget.Add(FAssetData(Sequence.Get()));
	Inputs.SourceMesh = Fixture.Source.Mesh.Get();
	Inputs.TargetMesh = Fixture.Target.Mesh.Get();
	Inputs.IKRetargetAsset = Fixture.Retargeter.Get();
	Inputs.TargetPath = TEXT("/IKRigScriptingTests");
	Inputs.bIncludeReferencedAssets = false;
	TArray<FAssetData> Results;
	Raised = CaptureScriptErrors([&]() { Results = UIKRetargetBatchOperation::RunBatchRetarget(Inputs); });
	TestRaisedNothing(*this, TEXT("The batch retarget raises nothing"), Raised);
	TArray<UObject*> BatchAssets;
	for (const FAssetData& Result : Results)
	{
		if (UObject* Asset = Result.GetAsset())
		{
			BatchAssets.Add(Asset);
		}
	}
	UAnimSequence* BatchSequence = BatchAssets.Num() == 1 ? Cast<UAnimSequence>(BatchAssets[0]) : nullptr;
	if (TestNotNull(TEXT("The batch retarget made one animation"), BatchSequence))
	{
		// every frame RetargetFrames returns is the frame the batch retarget wrote
		FAnimPoseEvaluationOptions TargetOptions;
		TargetOptions.OptionalSkeletalMesh = Fixture.Target.Mesh.Get();
		TargetOptions.bExtractRootMotion = false;
		TargetOptions.bIncorporateRootMotionIntoPose = true;
		TestEqual(TEXT("The batch animation has every frame"), BatchSequence->GetNumberOfSampledKeys(), NumFrames);
		for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
		{
			FAnimPose BatchFrame;
			UAnimPoseExtensions::GetAnimPoseAtFrame(BatchSequence, FrameIndex, TargetOptions, BatchFrame);
			for (const TCHAR* Bone : { TEXT("Pelvis"), TEXT("Spine"), TEXT("Head"), TEXT("Foot") })
			{
				TestTrue(*FString::Printf(TEXT("Frame %d of RetargetFrames matches the batch retarget at %s"), FrameIndex, Bone),
					BoneLocation(Frames[FrameIndex], Bone).Equals(BoneLocation(BatchFrame, Bone), 0.01));
			}

			// and its curves are the curves the batch retarget wrote, the copied one and the remapped one
			const FAnimExtractContext Context(static_cast<double>(BatchSequence->GetTimeAtFrame(FrameIndex)));
			for (const FName& Curve : { SpeedCurve, RemappedCurve })
			{
				const float BatchValue = BatchSequence->EvaluateCurveData(Curve, Context, true);
				TestTrue(*FString::Printf(TEXT("Frame %d of RetargetFrames has the batch retarget's %s curve"), FrameIndex, *Curve.ToString()),
					FMath::IsNearlyEqual(CurveWeight(Frames[FrameIndex], Curve), BatchValue, 0.001f));
			}
		}
	}
	ObjectTools::DeleteObjectsUnchecked(BatchAssets);
	Fixture.Target.Mesh->SetFlags(RF_Transient);

	// a range that is not in the animation raises a script error and returns nothing
	for (const FIntPoint& BadRange : { FIntPoint(-1, 3), FIntPoint(0, NumFrames), FIntPoint(5, 4), FIntPoint(NumFrames, -1) })
	{
		TArray<FAnimPose> Refused;
		Raised = CaptureScriptErrors([&]() { Refused = Evaluation->RetargetFrames(Fixture.Retargeter.Get(), Sequence.Get(), BadRange.X, BadRange.Y, {}); });
		TestTrue(*FString::Printf(TEXT("RetargetFrames returns nothing for frames %d to %d"), BadRange.X, BadRange.Y), Refused.IsEmpty());
		TestTrue(*FString::Printf(TEXT("RetargetFrames raises for frames %d to %d"), BadRange.X, BadRange.Y), Raised.Contains(TEXT("RetargetFrames")) && Raised.Contains(TEXT("are not in")));
	}
	TArray<FAnimPose> Refused;
	Raised = CaptureScriptErrors([&]() { Refused = Evaluation->RetargetFrames(Fixture.Retargeter.Get(), nullptr, 0, -1, {}); });
	TestTrue(TEXT("RetargetFrames raises for no animation"), Refused.IsEmpty() && Raised.Contains(TEXT("RetargetFrames")) && Raised.Contains(TEXT("No animation")));
	Raised = CaptureScriptErrors([&]() { Refused = Evaluation->RetargetFrames(Fixture.Retargeter.Get(), Sequence.Get(), 0, -1, { TEXT("NoSuchSet") }); });
	TestTrue(TEXT("RetargetFrames raises for an unknown override set"), Refused.IsEmpty() && Raised.Contains(TEXT("RetargetFrames")) && Raised.Contains(TEXT("Override set does not exist")));

	// an animation that has frames but no skeleton cannot be sampled, as the batch retarget refuses it
	TStrongObjectPtr<UAnimSequence> NoSkeleton(MakeSequence(Fixture.Source.Skeleton.Get()));
	NoSkeleton->SetSkeleton(nullptr);
	TestTrue(TEXT("The animation with no skeleton still has frames"), NoSkeleton->GetNumberOfSampledKeys() > 0 && !NoSkeleton->GetSkeleton());
	Raised = CaptureScriptErrors([&]() { Refused = Evaluation->RetargetFrames(Fixture.Retargeter.Get(), NoSkeleton.Get(), 0, -1, {}); });
	TestTrue(TEXT("RetargetFrames raises for an animation with no skeleton"), Refused.IsEmpty() && Raised.Contains(TEXT("RetargetFrames")) && Raised.Contains(TEXT("has no skeleton")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetEvaluationSkeletonOnlyBonesTest, "Animation.IKRig.Scripting.Evaluation.RetargetPoseWhenTheSkeletonHasBonesTheMeshLacks", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargetEvaluationSkeletonOnlyBonesTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectEvaluationWarnings(*this);

	const TStrongObjectPtr<UIKRetargetEvaluationSubsystem> Evaluation = MakeEvaluationSubsystem();
	FAlignableRetargeter Fixture;
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller))
	{
		return false;
	}

	// give the target mesh a skeleton that has an extra bone, 50 units up, between the pelvis and the spine; the mesh itself does not have it
	TStrongObjectPtr<USkeleton> SkeletonWithExtraBone(NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Transient));
	TStrongObjectPtr<USkeletalMesh> MeshWithExtraBone(NewObject<USkeletalMesh>(GetTransientPackage(), NAME_None, RF_Transient));
	{
		FReferenceSkeletonModifier Modifier(MeshWithExtraBone->GetRefSkeleton(), SkeletonWithExtraBone.Get());
		Modifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
		Modifier.Add(FMeshBoneInfo(TEXT("Pelvis"), TEXT("Pelvis"), 0), FTransform(FVector(0.0, 0.0, 100.0)));
		Modifier.Add(FMeshBoneInfo(TEXT("Extra"), TEXT("Extra"), 1), FTransform(FVector(0.0, 0.0, 50.0)));
		Modifier.Add(FMeshBoneInfo(TEXT("Spine"), TEXT("Spine"), 2), FTransform(FVector(0.0, 0.0, -30.0)));
		Modifier.Add(FMeshBoneInfo(TEXT("Head"), TEXT("Head"), 3), FTransform(FVector(0.0, 0.0, 40.0)));
		Modifier.Add(FMeshBoneInfo(TEXT("Thigh"), TEXT("Thigh"), 1), FTransform(FVector(0.0, 10.0, -5.0)));
		Modifier.Add(FMeshBoneInfo(TEXT("Foot"), TEXT("Foot"), 5), FTransform(FVector(0.0, 0.0, -95.0)));
	}
	MeshWithExtraBone->SetSkeleton(SkeletonWithExtraBone.Get());
	SkeletonWithExtraBone->MergeAllBonesToBoneTree(MeshWithExtraBone.Get(), false);
	Fixture.Target.Mesh->SetSkeleton(SkeletonWithExtraBone.Get());

	// the characters are the same, so the reference pose retargets to the target mesh's reference pose: the returned pose must place every
	// mesh bone where the mesh has it, not offset by the extra bone's reference transform
	FAnimPose Result;
	const FString Raised = CaptureScriptErrors([&]() { Result = Evaluation->RetargetPose(Fixture.Retargeter.Get(), ReferencePose(Fixture.Source.Skeleton.Get()), {}); });
	TestRaisedNothing(*this, TEXT("Retargeting onto a mesh whose skeleton has more bones raises nothing"), Raised);
	TestTrue(TEXT("The pelvis is where the mesh has it"), BoneLocation(Result, TEXT("Pelvis")).Equals(FVector(0.0, 0.0, 100.0), 0.01));
	TestTrue(TEXT("The spine is where the mesh has it"), BoneLocation(Result, TEXT("Spine")).Equals(FVector(0.0, 0.0, 120.0), 0.01));
	TestTrue(TEXT("The head is where the mesh has it"), BoneLocation(Result, TEXT("Head")).Equals(FVector(0.0, 0.0, 160.0), 0.01));
	TestTrue(TEXT("The foot is where the mesh has it"), BoneLocation(Result, TEXT("Foot")).Equals(FVector(0.0, 10.0, 0.0), 0.01));
	TestTrue(TEXT("The bone only the skeleton has keeps its reference transform under the pelvis"), BoneLocation(Result, TEXT("Extra")).Equals(FVector(0.0, 0.0, 150.0), 0.01));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetEvaluationMeshWithNoSkeletonTest, "Animation.IKRig.Scripting.Evaluation.MeshWithNoSkeletonIsRefused", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargetEvaluationMeshWithNoSkeletonTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectEvaluationWarnings(*this);

	const TStrongObjectPtr<UIKRetargetEvaluationSubsystem> Evaluation = MakeEvaluationSubsystem();
	FAlignableRetargeter Fixture;
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller))
	{
		return false;
	}

	// a mesh with the target's bones but no USkeleton: the IK Rigs and the retargeter still validate on its bones, but no pose can be made for it
	USkeleton* TargetSkeleton = Fixture.Target.Mesh->GetSkeleton();
	Fixture.Target.Mesh->SetSkeleton(nullptr);
	const FAnimPose SourceRefPose = ReferencePose(Fixture.Source.Skeleton.Get());
	TStrongObjectPtr<UAnimSequence> Sequence(MakeSequence(Fixture.Source.Skeleton.Get()));

	FAnimPose RefusedPose;
	FString Raised = CaptureScriptErrors([&]() { RefusedPose = Evaluation->RetargetPose(Fixture.Retargeter.Get(), SourceRefPose, {}); });
	TestTrue(TEXT("RetargetPose raises for a target mesh with no skeleton"), Raised.Contains(TEXT("RetargetPose")) && Raised.Contains(TEXT("has no skeleton")));
	TestFalse(TEXT("RetargetPose returns an empty pose for a target mesh with no skeleton"), UAnimPoseExtensions::IsValid(RefusedPose));

	Raised = CaptureScriptErrors([&]() { RefusedPose = Evaluation->RetargetFrame(Fixture.Retargeter.Get(), Sequence.Get(), 0, {}); });
	TestTrue(TEXT("RetargetFrame raises for a target mesh with no skeleton"), Raised.Contains(TEXT("RetargetFrame")) && Raised.Contains(TEXT("has no skeleton")));

	TArray<FAnimPose> RefusedPoses;
	Raised = CaptureScriptErrors([&]() { RefusedPoses = Evaluation->RetargetFrames(Fixture.Retargeter.Get(), Sequence.Get(), 0, -1, {}); });
	TestTrue(TEXT("RetargetFrames raises for a target mesh with no skeleton"), RefusedPoses.IsEmpty() && Raised.Contains(TEXT("RetargetFrames")) && Raised.Contains(TEXT("has no skeleton")));

	Raised = CaptureScriptErrors([&]() { RefusedPose = Evaluation->SolveIKRig(Fixture.Target.IKRig.Get(), FAnimPose(), {}, Fixture.Target.Mesh.Get(), FTransform::Identity); });
	TestTrue(TEXT("SolveIKRig raises for a mesh with no skeleton"), Raised.Contains(TEXT("SolveIKRig")) && Raised.Contains(TEXT("has no skeleton")));
	TestFalse(TEXT("SolveIKRig returns an empty pose for a mesh with no skeleton"), UAnimPoseExtensions::IsValid(RefusedPose));

	Fixture.Target.Mesh->SetSkeleton(TargetSkeleton);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetEvaluationSolveTest, "Animation.IKRig.Scripting.Evaluation.SolveIKRig", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargetEvaluationSolveTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectEvaluationWarnings(*this);

	const TStrongObjectPtr<UIKRetargetEvaluationSubsystem> Evaluation = MakeEvaluationSubsystem();

	// a Full Body IK solver rooted at the pelvis, with a goal on the foot
	FTestCharacter Character;
	UIKRigController* Rig = Character.RigController;
	if (!TestNotNull(TEXT("IK Rig controller"), Rig))
	{
		return false;
	}
	const int32 SolverIndex = Rig->AddSolver(FIKRigFullBodyIKSolver::StaticStruct()->GetPathName());
	Rig->SetStartBone(TEXT("Pelvis"), SolverIndex);
	const FName FootGoal = Rig->AddNewGoal(TEXT("FootGoal"), TEXT("Foot"));
	Rig->ConnectGoalToSolver(FootGoal, SolverIndex);

	// with no goals given, the foot stays where the input pose has it
	FAnimPose Result;
	FString Raised = CaptureScriptErrors([&]() { Result = Evaluation->SolveIKRig(Character.IKRig.Get(), FAnimPose(), {}, nullptr, FTransform::Identity); });
	TestRaisedNothing(*this, TEXT("Solving with no goals raises nothing"), Raised);
	TestTrue(TEXT("The solved pose is valid"), UAnimPoseExtensions::IsValid(Result));
	TestTrue(TEXT("With no goals the foot stays in its reference position"), BoneLocation(Result, TEXT("Foot")).Equals(FVector(0.0, 10.0, 0.0), 0.1));

	// a goal in component space moves the foot to it
	FIKRigGoal Goal;
	Goal.Name = FootGoal;
	Goal.Position = FVector(0.0, 10.0, 20.0);
	Goal.PositionSpace = EIKRigGoalSpace::Component;
	Goal.RotationAlpha = 0.0f;
	Raised = CaptureScriptErrors([&]() { Result = Evaluation->SolveIKRig(Character.IKRig.Get(), ReferencePose(Character.Skeleton.Get()), { Goal }, nullptr, FTransform::Identity); });
	TestRaisedNothing(*this, TEXT("Solving with a goal raises nothing"), Raised);
	TestTrue(TEXT("The foot reaches the goal"), BoneLocation(Result, TEXT("Foot")).Equals(Goal.Position, 1.0));

	// a World-space goal is brought into component space with the mesh's world transform
	const FTransform ComponentToWorld(FQuat(FVector::ZAxisVector, UE_HALF_PI), FVector(100.0, 50.0, 0.0));
	FIKRigGoal WorldGoal = Goal;
	WorldGoal.PositionSpace = EIKRigGoalSpace::World;
	WorldGoal.Position = ComponentToWorld.TransformPosition(Goal.Position);
	Raised = CaptureScriptErrors([&]() { Result = Evaluation->SolveIKRig(Character.IKRig.Get(), ReferencePose(Character.Skeleton.Get()), { WorldGoal }, nullptr, ComponentToWorld); });
	TestRaisedNothing(*this, TEXT("Solving with a World-space goal raises nothing"), Raised);
	TestTrue(TEXT("A World-space goal reaches the same place as the same goal in component space"), BoneLocation(Result, TEXT("Foot")).Equals(Goal.Position, 1.0));

	// what cannot be solved raises a script error and returns an empty pose
	auto ExpectRefused = [&](const TCHAR* What, TFunction<FAnimPose()> Call, const TCHAR* Expected)
	{
		FAnimPose Refused;
		const FString RaisedText = CaptureScriptErrors([&]() { Refused = Call(); });
		TestFalse(*FString::Printf(TEXT("SolveIKRig returns an empty pose for %s"), What), UAnimPoseExtensions::IsValid(Refused));
		TestTrue(*FString::Printf(TEXT("SolveIKRig raises for %s"), What), RaisedText.Contains(TEXT("SolveIKRig")) && RaisedText.Contains(Expected));
	};
	FIKRigGoal UnknownGoal;
	UnknownGoal.Name = TEXT("NoSuchGoal");
	ExpectRefused(TEXT("an unknown goal"), [&]() { return Evaluation->SolveIKRig(Character.IKRig.Get(), FAnimPose(), { UnknownGoal }, nullptr, FTransform::Identity); }, TEXT("has no goal named"));
	ExpectRefused(TEXT("no IK Rig"), [&]() { return Evaluation->SolveIKRig(nullptr, FAnimPose(), {}, nullptr, FTransform::Identity); }, TEXT("No IK Rig"));

	TStrongObjectPtr<UIKRigDefinition> NoMesh(NewObject<UIKRigDefinition>(GetTransientPackage(), NAME_None, RF_Transient));
	ExpectRefused(TEXT("an IK Rig with no mesh"), [&]() { return Evaluation->SolveIKRig(NoMesh.Get(), FAnimPose(), {}, nullptr, FTransform::Identity); }, TEXT("no skeletal mesh"));

	// a mesh of the same skeleton without the bones the solver and the goal need: the IK Rig cannot run on it
	TStrongObjectPtr<USkeletalMesh> RootAndPelvis(MakeRootAndPelvisMesh(Character.Skeleton.Get()));
	ExpectRefused(TEXT("a mesh the IK Rig cannot run on"), [&]() { return Evaluation->SolveIKRig(Character.IKRig.Get(), FAnimPose(), {}, RootAndPelvis.Get(), FTransform::Identity); },
		TEXT("cannot run on this mesh"));

	// an input pose of a skeleton that lacks bones of the mesh
	TStrongObjectPtr<USkeleton> SmallSkeleton(NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Transient));
	TStrongObjectPtr<USkeletalMesh> SmallMesh(MakeRootAndPelvisMesh(SmallSkeleton.Get()));
	SmallSkeleton->MergeAllBonesToBoneTree(SmallMesh.Get(), false);
	ExpectRefused(TEXT("an input pose that lacks a bone of the mesh"), [&]() { return Evaluation->SolveIKRig(Character.IKRig.Get(), ReferencePose(SmallSkeleton.Get()), {}, nullptr, FTransform::Identity); },
		TEXT("has no bone"));

	return true;
}

PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS

#endif // WITH_DEV_AUTOMATION_TESTS
