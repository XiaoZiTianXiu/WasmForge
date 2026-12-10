// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineFootContactCalibration.h"
#include "AnimGenOfflineFootContactData.h"
#include "AnimGenOfflineFootContactDrawing.h"
#include "AnimGenOfflineFrameData.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AnimationRuntime.h"
#include "DrawDebugLibrary.h"
#include "Engine/SkeletalMesh.h"
#include "ISequencer.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "ReferenceSkeleton.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "Tests/AnimGenOfflineRegressionFixtures.h"
#include "Tests/AnimGenOfflineTestFixtures.h"
#include "Templates/SharedPointer.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

// 1. Transform paired contact positions at several scales and yaw angles and derive their drawing rotation.
// 2. Verify the footprint forward axis follows the projected rear to front heading.
// 3. Reject coincident, vertical, and nearly vertical headings so drawing can use its circle fallback.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineFootCalibrationMathTest,
	"Animation.AnimGenOffline.Core.FootCalibration.Geometry", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineFootCalibrationMathTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	for (const double Scale : {0.01, 1.0, 100.0})
	{
		for (const double Yaw : {0.0, 47.0, 160.0, 271.0})
		{
			const FTransform Placement(FRotator(0.0, Yaw, 0.0), FVector(50.0, -70.0, 30.0), FVector(Scale));
			const FVector RearPosition = Placement.TransformPosition(FVector(-12.0, 0.0, 3.0));
			const FVector FrontPosition = Placement.TransformPosition(FVector(12.0, 0.0, 0.0));
			const FVector Expected = Placement.GetRotation().RotateVector(FVector::XAxisVector);
			FRotator DrawingRotation;
			TestTrue(TEXT("Paired positions produce a drawing rotation"),
				TryGetFootContactRotation(FrontPosition - RearPosition, DrawingRotation));
			const FVector DrawnAxis = DrawingRotation.RotateVector(FVector::XAxisVector);
			TestTrue(TEXT("The outline follows the projected rear to front heading"), DrawnAxis.Equals(Expected, 0.000001));
		}
	}
	FRotator DrawingRotation;
	TestFalse(TEXT("Coincident contacts cannot establish forward"), TryGetFootContactRotation(FVector::ZeroVector, DrawingRotation));
	TestFalse(TEXT("An upright foot has no stable ground heading"), TryGetFootContactRotation(FVector::ZAxisVector, DrawingRotation));
	TestFalse(TEXT("Nearly vertical contacts cannot establish forward"), TryGetFootContactRotation(FVector(0.01, 0.0, 10.0), DrawingRotation));
	return true;
}

// 1. Build paired contacts with saved world positions and no stored heading and draw them into a debug buffer.
// 2. Verify the footprint segment count and vertices follow the paired bone heading.
// 3. Make the contacts coincident and verify drawing uses the circle segment count.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineFootCalibrationDrawingTest,
	"Animation.AnimGenOffline.Core.FootCalibration.Drawing", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineFootCalibrationDrawingTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	FAnimGenOfflineFootContactDebugData Contacts;
	Contacts.InitFromDenseFlags(1, FFrameRate(30, 1), {TEXT("Rear"), TEXT("Front")}, {true, true});
	Contacts.AddFootPair(0, 1);
	const FVector RearPosition(40.0, 50.0, 8.0);
	const FVector FrontPosition(58.0, 62.0, 2.0);
	Contacts.SetWorldPositions(0, {RearPosition});
	Contacts.SetWorldPositions(1, {FrontPosition});
	TStrongObjectPtr<UAnimGenOfflineGeneratorSection> Section(NewObject<UAnimGenOfflineGeneratorSection>());
	const TSharedPtr<FDebugDrawerCanvasBuffer> DrawBuffer = MakeShared<FDebugDrawerCanvasBuffer>();
	const FDebugDrawer Drawer(DrawBuffer);
	FFootContactDrawScratch Scratch;
	FFootContactDrawParams DrawParams;
	DrawFootContactDebugData(Drawer, Contacts, *Section, nullptr, Scratch, DrawParams);
	const TConstArrayView<FVector2D> Outline = UDrawDebugLibrary::GetDebugFootOutline();
	if (!TestEqual(TEXT("Paired positions without stored directions draw a footprint"), DrawBuffer->LineSegments.Num(), Outline.Num()))
	{
		return false;
	}
	const FVector Heading(FrontPosition.X - RearPosition.X, FrontPosition.Y - RearPosition.Y, 0.0);
	const double Yaw = FMath::Atan2(Heading.Y, Heading.X);
	const FRotator Rotation(0.0, FMath::RadiansToDegrees(Yaw), 0.0);
	const FVector Center((RearPosition.X + FrontPosition.X) * 0.5,
		(RearPosition.Y + FrontPosition.Y) * 0.5, DrawParams.CircleLiftZCm);
	for (int32 PointIndex = 0; PointIndex < Outline.Num(); ++PointIndex)
	{
		const FVector Expected = Center + Rotation.RotateVector(FVector(Outline[PointIndex].X, Outline[PointIndex].Y, 0.0));
		TestTrue(TEXT("Footprint vertices follow the paired bone heading"),
			DrawBuffer->LineSegments[PointIndex].Key.Equals(Expected, 0.000001));
	}
	DrawBuffer->LineSegments.Reset();
	Contacts.SetWorldPositions(1, {RearPosition});
	DrawFootContactDebugData(Drawer, Contacts, *Section, nullptr, Scratch, DrawParams);
	TestEqual(TEXT("Coincident contacts draw a circle"), DrawBuffer->LineSegments.Num(), DrawParams.NumCircleSegments);
	return true;
}

// 1. Build a paired foot planted on frames 0 to 3 with a small drift inside the split distance and on frames 6 to 9, so two footsteps.
// 2. Draw without a playhead and verify exactly two dim outlines, the first one at the middle sample (frame 1) of its footstep.
// 3. Draw with the playhead on frame 2 and verify one bright outline at frame 2 plus one dim outline, so no dim duplicate under it.
// 4. Make the second footstep slide 1 cm per frame and verify the sample 3 cm from its first frame (frame 9) starts a third footstep there.
// 5. Lift the second footstep's heel 2 cm per frame in place and verify it stays one footstep, since the split is measured on the ground plane.
// 6. Turn its toe 1 cm per frame around the planted heel and verify the front joint also splits the footstep.
// 7. Make the second footstep stand still again, draw the two points unpaired and verify one circle per footstep and point.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineFootContactFootstepDrawingTest,
	"Animation.AnimGenOffline.Core.FootCalibration.FootstepDrawing", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineFootContactFootstepDrawingTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	constexpr int32 NumFrames = 12;
	constexpr int32 NumPoints = 2;
	TArray<bool> Flags;
	Flags.Init(false, NumFrames * NumPoints);
	for (const int32 PlantedFrame : {0, 1, 2, 3, 6, 7, 8, 9})
	{
		Flags[PlantedFrame * NumPoints] = true;
		Flags[PlantedFrame * NumPoints + 1] = true;
	}
	TArray<FVector> RearPositions;
	TArray<FVector> FrontPositions;
	RearPositions.SetNumZeroed(NumFrames);
	FrontPositions.SetNumZeroed(NumFrames);
	const FVector FootLength(20.0, 0.0, 0.0);
	for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
	{
		// The first footstep drifts 0.5 cm per frame, which stays within the 2 cm split distance.
		RearPositions[FrameIndex] = FrameIndex < 6 ? FVector(0.5 * FrameIndex, 0.0, 0.0) : FVector(100.0, 0.0, 0.0);
		FrontPositions[FrameIndex] = RearPositions[FrameIndex] + FootLength;
	}

	FAnimGenOfflineFootContactDebugData Contacts;
	Contacts.InitFromDenseFlags(NumFrames, FFrameRate(30, 1), {TEXT("Rear"), TEXT("Front")}, Flags);
	Contacts.AddFootPair(0, 1);
	Contacts.SetWorldPositions(0, RearPositions);
	Contacts.SetWorldPositions(1, FrontPositions);

	const TSharedPtr<FDebugDrawerCanvasBuffer> DrawBuffer = MakeShared<FDebugDrawerCanvasBuffer>();
	const FDebugDrawer Drawer(DrawBuffer);
	FFootContactDrawScratch Scratch;
	const FFootContactDrawParams DrawParams;
	const TConstArrayView<FVector2D> Outline = UDrawDebugLibrary::GetDebugFootOutline();
	const auto OutlineStart = [&DrawParams, &Outline, &RearPositions, &FrontPositions](int32 FrameIndex)
		{
			const FVector Center((RearPositions[FrameIndex].X + FrontPositions[FrameIndex].X) * 0.5,
				(RearPositions[FrameIndex].Y + FrontPositions[FrameIndex].Y) * 0.5, DrawParams.CircleLiftZCm);
			return Center + FVector(Outline[0].X, Outline[0].Y, 0.0);
		};
	const auto ResetBuffer = [&DrawBuffer]()
		{
			DrawBuffer->LineSegments.Reset();
			DrawBuffer->Thicknesses.Reset();
			DrawBuffer->Colors.Reset();
			DrawBuffer->PrimitiveNums.Reset();
			DrawBuffer->PrimitiveTypes.Reset();
		};
	const auto CountBrightMarkers = [&DrawBuffer]()
		{
			int32 NumBright = 0;
			for (const float Thickness : DrawBuffer->Thicknesses)
			{
				NumBright += Thickness > 0.0f ? 1 : 0;
			}
			return NumBright;
		};

	DrawFootContactDebugData(Drawer, Contacts, INDEX_NONE, Scratch, DrawParams);
	if (!TestEqual(TEXT("Two footsteps draw two outlines"), DrawBuffer->LineSegments.Num(), 2 * Outline.Num()))
	{
		return false;
	}
	TestEqual(TEXT("Without a playhead every outline is dim"), CountBrightMarkers(), 0);
	TestTrue(TEXT("A footstep draws at its middle sample"), DrawBuffer->LineSegments[0].Key.Equals(OutlineStart(1), 0.000001));

	ResetBuffer();
	DrawFootContactDebugData(Drawer, Contacts, 2, Scratch, DrawParams);
	if (!TestEqual(TEXT("The playhead footstep replaces its dim outline"), DrawBuffer->LineSegments.Num(), 2 * Outline.Num()))
	{
		return false;
	}
	TestEqual(TEXT("Only the playhead footstep is bright"), CountBrightMarkers(), 1);
	TestTrue(TEXT("The playhead outline is the bright one"), DrawBuffer->Thicknesses.Num() > 0 && DrawBuffer->Thicknesses[0] > 0.0f);
	TestTrue(TEXT("The bright outline follows the playhead frame"), DrawBuffer->LineSegments[0].Key.Equals(OutlineStart(2), 0.000001));

	// Rebuilds the second footstep (frames 6 to 9) from per frame rear and front offsets and draws without a playhead.
	const auto DrawSecondFootstep = [&Contacts, &RearPositions, &FrontPositions, &FootLength, &Drawer, &Scratch, &DrawParams, &ResetBuffer](
		const FVector& RearStep, const FVector& FrontStep)
		{
			for (int32 FrameIndex = 6; FrameIndex <= 9; ++FrameIndex)
			{
				RearPositions[FrameIndex] = FVector(100.0, 0.0, 0.0) + RearStep * (FrameIndex - 6);
				FrontPositions[FrameIndex] = RearPositions[FrameIndex] + FootLength + FrontStep * (FrameIndex - 6);
			}
			Contacts.SetWorldPositions(0, RearPositions);
			Contacts.SetWorldPositions(1, FrontPositions);
			ResetBuffer();
			DrawFootContactDebugData(Drawer, Contacts, INDEX_NONE, Scratch, DrawParams);
		};

	DrawSecondFootstep(FVector(1.0, 0.0, 0.0), FVector::ZeroVector);
	if (!TestEqual(TEXT("A foot sliding past the split distance starts a new footstep"), DrawBuffer->LineSegments.Num(), 3 * Outline.Num()))
	{
		return false;
	}
	TestTrue(TEXT("The new footstep starts at the first sample past the split distance"),
		DrawBuffer->LineSegments[2 * Outline.Num()].Key.Equals(OutlineStart(9), 0.000001));
	DrawSecondFootstep(FVector(0.0, 0.0, 2.0), FVector::ZeroVector);
	TestEqual(TEXT("A heel lifting in place keeps one footstep"), DrawBuffer->LineSegments.Num(), 2 * Outline.Num());
	DrawSecondFootstep(FVector::ZeroVector, FVector(0.0, 1.0, 0.0));
	TestEqual(TEXT("A toe turning around a planted heel starts a new footstep"), DrawBuffer->LineSegments.Num(), 3 * Outline.Num());
	DrawSecondFootstep(FVector::ZeroVector, FVector::ZeroVector);

	FAnimGenOfflineFootContactDebugData UnpairedContacts;
	UnpairedContacts.InitFromDenseFlags(NumFrames, FFrameRate(30, 1), {TEXT("Rear"), TEXT("Front")}, Flags);
	UnpairedContacts.SetWorldPositions(0, RearPositions);
	UnpairedContacts.SetWorldPositions(1, RearPositions);
	ResetBuffer();
	DrawFootContactDebugData(Drawer, UnpairedContacts, INDEX_NONE, Scratch, DrawParams);
	TestEqual(TEXT("Unpaired points draw one circle per footstep"), DrawBuffer->LineSegments.Num(), 2 * 2 * DrawParams.NumCircleSegments);
	return true;
}

// 1. Initialize contact samples, reject an invalid direction count, and store headings.
// 2. Transform positions and headings and verify directions rotate without translation and survive serialization.
// 3. Replace saved positions and reset directions and verify captured headings clear.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineFootCalibrationStorageTest,
	"Animation.AnimGenOffline.Core.FootCalibration.Storage", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineFootCalibrationStorageTest::RunTest(const FString& Parameters)
{
	FAnimGenOfflineFootContactDebugData Contacts;
	Contacts.InitFromDenseFlags(2, FFrameRate(30, 1), {TEXT("RearContact"), TEXT("FrontContact")}, {true, true, true, true});
	Contacts.AddFootPair(0, 1);
	const TArray<FVector> Positions = {FVector(1.0, 2.0, 3.0), FVector(4.0, 5.0, 6.0)};
	Contacts.SetWorldPositions(0, Positions);
	Contacts.SetWorldPositions(1, Positions);
	TestTrue(TEXT("Uncalibrated samples default to zero"), Contacts.GetContactPoint(0).Contacts[0].WorldForward.IsZero());
	TestFalse(TEXT("Wrong frame counts are rejected"), Contacts.SetWorldDirections(0, {}));
	TestTrue(TEXT("Directions captured"), Contacts.SetWorldDirections(0, {FVector::XAxisVector, FVector::YAxisVector}));
	const FTransform Placement(FRotator(0.0, 90.0, 0.0), FVector(500.0, 900.0, 0.0), FVector(2.0));
	Contacts.TransformPositions(Placement);
	TestTrue(TEXT("Directions rotate without translation"), Contacts.GetContactPoint(0).Contacts[0].WorldForward.Equals(FVector::YAxisVector, 0.000001));
	TestTrue(TEXT("Positions keep their existing transform behavior"), Contacts.GetContactPoint(0).Contacts[0].WorldPosition.Equals(Placement.TransformPosition(Positions[0])));

	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);
	FObjectAndNameAsStringProxyArchive SaveArchive(Writer, false);
	FAnimGenOfflineFootContactDebugData::StaticStruct()->SerializeItem(SaveArchive, &Contacts, nullptr);
	FAnimGenOfflineFootContactDebugData Restored;
	FMemoryReader Reader(Bytes);
	FObjectAndNameAsStringProxyArchive LoadArchive(Reader, false);
	FAnimGenOfflineFootContactDebugData::StaticStruct()->SerializeItem(LoadArchive, &Restored, nullptr);
	TestTrue(TEXT("Saved calibration survives reload"), Restored.GetContactPoint(0).Contacts[0].WorldForward.Equals(FVector::YAxisVector, 0.000001));
	Restored.SetWorldPositions(0, Positions);
	TestTrue(TEXT("Replacing positions invalidates stale calibration"), Restored.GetContactPoint(0).Contacts[0].WorldForward.IsZero());
	Contacts.ResetWorldDirections();
	TestTrue(TEXT("Failed recalibration can clear prior directions"), Contacts.GetContactPoint(0).Contacts[1].WorldForward.IsZero());
	return true;
}

// 1. Load each UEFN, UE4, Manny, or Quinn mesh and create an animation and a mesh containing its skeleton without geometry.
// 2. Capture paired foot and ball directions, compare normalized headings with the reference pose, and verify footprint rotation is available.
// 3. Replace the bone mappings with missing names and verify captured headings clear.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FAnimGenOfflineFootCalibrationMeshTest,
	"Animation.AnimGenOffline.Core.FootCalibration.CharacterMeshes", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FAnimGenOfflineFootCalibrationMeshTest::GetTests(TArray<FString>& OutNames, TArray<FString>& OutCommands) const
{
	using namespace UE::AnimGenOffline::Tests::TestAssetPaths;
	OutNames = {TEXT("UEFN"), TEXT("UE4"), TEXT("Manny"), TEXT("Quinn")};
	OutCommands = {UEFNMannequinMesh, UE4MannequinMesh, MannyMesh, QuinnMesh};
}

bool FAnimGenOfflineFootCalibrationMeshTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	TStrongObjectPtr<USkeletalMesh> Mesh(LoadObject<USkeletalMesh>(nullptr, *Parameters));
	USkeletalMesh* CharacterMesh = Mesh.Get();
	TestNotNull(TEXT("Character mesh"), CharacterMesh);
	if (CharacterMesh == nullptr)
	{
		return false;
	}
	USkeleton* Skeleton = CharacterMesh->GetSkeleton();
	TestNotNull(TEXT("Character skeleton"), Skeleton);
	if (Skeleton == nullptr)
	{
		return false;
	}
	TStrongObjectPtr<UAnimSequence> Animation(NewObject<UAnimSequence>());
	Animation->SetSkeleton(Skeleton);
	IAnimationDataController& Controller = Animation->GetController();
	Controller.InitializeModel();
	Controller.SetFrameRate(FFrameRate(30, 1), false);
	Controller.SetNumberOfFrames(1, false);
	Controller.NotifyPopulated();
	FAnimGenOfflineFootContactDebugData Contacts;
	Contacts.InitFromDenseFlags(1, FFrameRate(30, 1),
		{TEXT("RearA"), TEXT("FrontA"), TEXT("RearB"), TEXT("FrontB")}, {true, true, true, true});
	Contacts.AddFootPair(0, 1);
	Contacts.AddFootPair(2, 3);
	for (int32 PointIndex = 0; PointIndex < Contacts.GetNumContactPoints(); ++PointIndex)
	{
		Contacts.SetWorldPositions(PointIndex, {FVector::ZeroVector});
	}
	const TArray<FName> BoneNames = {FName("foot_l"), FName("ball_l"), FName("foot_r"), FName("ball_r")};
	const TArray<FTransform> Trajectory = {FTransform::Identity};
	TStrongObjectPtr<USkeletalMesh> BoneOnlyMesh(NewObject<USkeletalMesh>());
	BoneOnlyMesh->SetRefSkeleton(CharacterMesh->GetRefSkeleton());
	CaptureFootContactDirections(*BoneOnlyMesh, *Animation, BoneNames, Trajectory, Contacts);
	const FReferenceSkeleton& ReferenceSkeleton = CharacterMesh->GetRefSkeleton();
	TArray<FTransform> ReferencePose;
	ReferencePose.SetNumUninitialized(ReferenceSkeleton.GetNum());
	FAnimationRuntime::FillUpComponentSpaceTransforms(ReferenceSkeleton, ReferenceSkeleton.GetRefBonePose(), ReferencePose);
	for (int32 PairIndex = 0; PairIndex < Contacts.GetNumFootPairs(); ++PairIndex)
	{
		const FAnimGenOfflineFootContactPair& Pair = Contacts.GetFootPair(PairIndex);
		const int32 RearBoneIndex = ReferenceSkeleton.FindBoneIndex(BoneNames[Pair.RearPointIndex]);
		const int32 FrontBoneIndex = ReferenceSkeleton.FindBoneIndex(BoneNames[Pair.FrontPointIndex]);
		if (!TestTrue(TEXT("Both paired bones exist"), ReferencePose.IsValidIndex(RearBoneIndex) && ReferencePose.IsValidIndex(FrontBoneIndex)))
		{
			return false;
		}
		const FVector Expected = (ReferencePose[FrontBoneIndex].GetLocation() - ReferencePose[RearBoneIndex].GetLocation()).GetSafeNormal();
		const FVector Actual = Contacts.GetContactPoint(Pair.RearPointIndex).Contacts[0].WorldForward;
		TestTrue(TEXT("Bone pair establishes a normalized direction"), Actual.IsNormalized());
		TestTrue(TEXT("Heading follows the mapped rear and front bones"), Actual.Equals(Expected, 0.000001));
		FRotator DrawingRotation;
		TestTrue(TEXT("Body mesh supports an oriented footprint"), TryGetFootContactRotation(Actual, DrawingRotation));
		TestTrue(TEXT("Front contacts have no extra foot direction"), Contacts.GetContactPoint(Pair.FrontPointIndex).Contacts[0].WorldForward.IsZero());
	}
	TArray<FName> MissingBones;
	MissingBones.Init(NAME_None, BoneNames.Num());
	CaptureFootContactDirections(*BoneOnlyMesh, *Animation, MissingBones, Trajectory, Contacts);
	TestTrue(TEXT("Missing target mappings clear directions"),
		Contacts.GetContactPoint(0).Contacts[0].WorldForward.IsZero() && Contacts.GetContactPoint(2).Contacts[0].WorldForward.IsZero());
	return true;
}

// 1. Create a character and three frames of changing foot and toe poses with a translated and rotated trajectory.
// 2. Bake directly or through retargeting and compare each captured heading with the final bone positions in trajectory space.
// 3. Delete the character binding and actor and close the temporary sequence fixture.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FAnimGenOfflineFootCalibrationBakeTest,
	"Animation.AnimGenOffline.Core.FootCalibration.Bake", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FAnimGenOfflineFootCalibrationBakeTest::GetTests(TArray<FString>& OutNames, TArray<FString>& OutCommands) const
{
	using namespace UE::AnimGenOffline::Tests::TestAssetPaths;
	OutNames = {TEXT("Direct"), TEXT("Retargeted")};
	OutCommands = {MannyMesh, UEFNMannequinMesh};
}

bool FAnimGenOfflineFootCalibrationBakeTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	TStrongObjectPtr<USkeletalMesh> SourceMesh(LoadObject<USkeletalMesh>(nullptr, Tests::TestAssetPaths::MannyMesh));
	TStrongObjectPtr<USkeletalMesh> TargetMesh(LoadObject<USkeletalMesh>(nullptr, *Parameters));
	USkeletalMesh* SourceCharacterMesh = SourceMesh.Get();
	USkeletalMesh* TargetCharacterMesh = TargetMesh.Get();
	TestNotNull(TEXT("Source mesh"), SourceCharacterMesh);
	TestNotNull(TEXT("Target mesh"), TargetCharacterMesh);
	if (SourceCharacterMesh == nullptr || TargetCharacterMesh == nullptr)
	{
		return false;
	}
	Tests::FAnimGenOfflineTestLevelSequence TestSequence(TEXT("LS_FootCalibration"));
	if (!TestTrue(TEXT("Test sequence opens"), TestSequence.IsOpen()))
	{
		return false;
	}
	const TSharedPtr<ISequencer> Sequencer = TestSequence.GetSequencer();
	UMovieScene* MovieScene = TestSequence.GetMovieScene();
	if (!Sequencer.IsValid() || MovieScene == nullptr)
	{
		return false;
	}
	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterInput Input;
	Input.SkeletalMesh = TargetCharacterMesh;
	Input.bSpawnable = true;
	Input.bCreateSpline = false;
	Input.bSetupLayeredControlRig = false;
	Input.PoseGenerator = NewObject<UAnimGenOfflineRegressionGenerator>();
	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
	if (!TestTrue(TEXT("Character creation succeeds"), FAnimGenOfflineEditorHelpers::CreateCharacter(Input, Creation)))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		FAnimGenOfflineEditorHelpers::DeleteBindingAndActor(
			*Sequencer, *MovieScene, Creation.MainActorBinding);
	};
	UAnimGenOfflineGeneratorSection* Section = Creation.GeneratorSection.Get();
	TestNotNull(TEXT("Generator section"), Section);
	if (Section == nullptr)
	{
		return false;
	}
	TStrongObjectPtr<UAnimGenOfflineRegressionEditor> Editor(NewObject<UAnimGenOfflineRegressionEditor>());
	Editor->SetPoseGenerator(Section->GetPoseGenerator());
	const FReferenceSkeleton& SourceSkeleton = SourceCharacterMesh->GetRefSkeleton();
	TArray<FName> SourceBoneNames;
	SourceBoneNames.Reserve(SourceSkeleton.GetNum());
	for (int32 BoneIndex = 0; BoneIndex < SourceSkeleton.GetNum(); ++BoneIndex)
	{
		SourceBoneNames.Add(SourceSkeleton.GetBoneName(BoneIndex));
	}
	constexpr int32 NumFrames = 3;
	FAnimGenOfflineFrameData Frames(NumFrames, SourceBoneNames, FFrameRate(30, 1));
	TArray<FTransform> Trajectory;
	Trajectory.Init(FTransform(FRotator(0.0, 38.0, 0.0), FVector(600.0, -200.0, 0.0)), NumFrames);
	for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
	{
		for (int32 BoneIndex = 0; BoneIndex < SourceSkeleton.GetNum(); ++BoneIndex)
		{
			FTransform LocalTransform = SourceSkeleton.GetRefBonePose()[BoneIndex];
			if (SourceBoneNames[BoneIndex] == FName("foot_r"))
			{
				LocalTransform.SetRotation(FQuat(FRotator(15.0 * FrameIndex, 7.0 * FrameIndex, 10.0 * FrameIndex)) * LocalTransform.GetRotation());
			}
			if (SourceBoneNames[BoneIndex] == FName("ball_r"))
			{
				LocalTransform.AddToTranslation(FVector(2.0 * FrameIndex, 3.0 * FrameIndex, 0.0));
			}
			Frames.SetBoneTransform(FrameIndex, BoneIndex, LocalTransform);
		}
	}
	Frames.SetTrajectoryTransforms(Trajectory);
	Section->SetFrameData(MoveTemp(Frames));
	FAnimGenOfflineFootContactDebugData Contacts;
	Contacts.InitFromDenseFlags(NumFrames, FFrameRate(30, 1), {TEXT("foot_r"), TEXT("ball_r")}, {true, true, true, true, true, true});
	Contacts.AddFootPair(0, 1);
	TArray<FVector> Positions;
	Positions.Init(FVector::ZeroVector, NumFrames);
	Contacts.SetWorldPositions(0, Positions);
	Contacts.SetWorldPositions(1, Positions);
	Section->SetFootContactDebugData(MoveTemp(Contacts));
	if (!TestTrue(TEXT("Baking succeeds"), Editor->ApplyFrameDataToAnimSequence(*Section, SourceCharacterMesh, *Sequencer, false)))
	{
		return false;
	}
	const FAnimGenOfflineFootContactDebugData& BakedContacts = Section->GetFootContactDebugData();
	const FReferenceSkeleton& TargetSkeleton = TargetCharacterMesh->GetRefSkeleton();
	const int32 FootIndex = TargetSkeleton.FindBoneIndex(FName("foot_r"));
	const int32 BallIndex = TargetSkeleton.FindBoneIndex(FName("ball_r"));
	if (!TestTrue(TEXT("Target contact bones exist"), FootIndex != INDEX_NONE && BallIndex != INDEX_NONE))
	{
		return false;
	}
	const UAnimSequence* Animation = Section->GetAnimSequence();
	TestNotNull(TEXT("Baked animation"), Animation);
	if (Animation == nullptr)
	{
		return false;
	}
	const IAnimationDataModel* Model = Animation->GetDataModel();
	TestNotNull(TEXT("Baked animation model"), Model);
	if (Model == nullptr)
	{
		return false;
	}
	if (!TestEqual(TEXT("Baked rear samples"), BakedContacts.GetContactPoint(0).Contacts.Num(), NumFrames))
	{
		return false;
	}
	TArray<FTransform> LocalPose = TargetSkeleton.GetRefBonePose();
	TArray<FTransform> ComponentPose;
	ComponentPose.SetNumUninitialized(LocalPose.Num());
	for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
	{
		for (int32 BoneIndex = 0; BoneIndex < LocalPose.Num(); ++BoneIndex)
		{
			const FName BoneName = TargetSkeleton.GetBoneName(BoneIndex);
			if (Model->IsValidBoneTrackName(BoneName))
			{
				LocalPose[BoneIndex] = Model->GetBoneTrackTransform(BoneName, FFrameNumber(FrameIndex));
			}
		}
		FAnimationRuntime::FillUpComponentSpaceTransforms(TargetSkeleton, LocalPose, ComponentPose);
		const FVector Expected = Trajectory[FrameIndex].TransformVector(
			ComponentPose[BallIndex].GetLocation() - ComponentPose[FootIndex].GetLocation()).GetSafeNormal();
		const FVector Actual = BakedContacts.GetContactPoint(0).Contacts[FrameIndex].WorldForward;
		TestTrue(TEXT("Baked samples carry bone directions"), Actual.IsNormalized());
		TestTrue(TEXT("Final foot and toe positions determine heading after trajectory rotation"), Actual.Equals(Expected, 0.00001));
	}
	return true;
}

#endif
