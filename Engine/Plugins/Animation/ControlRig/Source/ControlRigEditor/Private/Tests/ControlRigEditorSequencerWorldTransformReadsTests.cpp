// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigSequencerEditorLibrary.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/SkeletalMeshActor.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "ISequencer.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Misc/AutomationTest.h"
#include "MovieScene.h"
#include "Rigs/RigHierarchy.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Tests/ControlRigEditorSequencerTestUtilities.h"

namespace UE::ControlRigEditor::Tests::WorldTransformReads
{
	void MovePlayhead(const FControlRigSequenceFixture& InFixture, int32 InDisplayFrame)
	{
		if (const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer())
		{
			const UMovieScene* MovieScene = InFixture.Sequence->GetMovieScene();
			Sequencer->SetGlobalTime(FFrameRate::TransformTime(FFrameTime(InDisplayFrame), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()));
		}
	}

	/** True when any of the control's first three float channels on the fixture section has a key at a display rate frame. */
	bool HasKeyAt(const FControlRigSequenceFixture& InFixture, FName InControl, int32 InDisplayFrame)
	{
		const FChannelMapInfo* ChannelInfo = InFixture.Section->ControlChannelMap.Find(InControl);
		TArrayView<FMovieSceneFloatChannel*> Channels = InFixture.Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
		const UMovieScene* MovieScene = InFixture.Sequence->GetMovieScene();
		const FFrameNumber Tick = FFrameRate::TransformTime(FFrameTime(InDisplayFrame), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).RoundToFrame();
		for (int32 Offset = 0; ChannelInfo && Offset < 3; ++Offset)
		{
			const int32 ChannelIndex = ChannelInfo->ChannelIndex + Offset;
			if (Channels.IsValidIndex(ChannelIndex) && Channels[ChannelIndex]->GetData().FindKey(Tick) != INDEX_NONE)
			{
				return true;
			}
		}
		return false;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerWorldTransformReadsCurrentFrameTest,
	"AI.ControlRigEditorSequencer.WorldTransformReads.CurrentFrame",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerWorldTransformReadsCurrentFrameTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;

	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open"), Fixture.IsValid()))
	{
		return false;
	}
	FBoundSkeletalCube Cube(Fixture, FTransform::Identity);
	if (!TestTrue(TEXT("A second actor is bound in the sequence"), Cube.IsValid()))
	{
		return false;
	}
	UMovieScene3DTransformSection* Section = AddTransformSection(Fixture, Cube.Binding.BindingID);
	if (!TestNotNull(TEXT("The actor has a Transform section"), Section))
	{
		return false;
	}
	KeyTransform(Fixture, Section, 0, FTransform(FVector(0.0, 0.0, 0.0)));
	KeyTransform(Fixture, Section, 30, FTransform(FVector(300.0, 0.0, 0.0)));
	WorldTransformReads::MovePlayhead(Fixture, 0);
	ULevelSequenceEditorBlueprintLibrary::ForceUpdate();

	ULevelSequence* Sequence = Fixture.Sequence.Get();
	AActor* Actor = Cube.Actor.Get();
	const TArray<FString> Errors = CaptureScriptErrors([this, Sequence, Actor]()
	{
		const double AtThirty = UControlRigSequencerEditorLibrary::GetActorWorldTransform(Sequence, Actor, FFrameNumber(30)).GetLocation().X;
		TestEqual(TEXT("A read at frame 30 evaluates frame 30"), AtThirty, 300.0, 0.01);
		TestEqual(TEXT("After the read the actor is back at the current frame"), Actor->GetActorLocation().X, 0.0, 0.01);
		const double AtCurrent = UControlRigSequencerEditorLibrary::GetActorWorldTransform(Sequence, Actor, FFrameNumber(0)).GetLocation().X;
		TestEqual(TEXT("A read at the current frame after a read elsewhere returns the current pose"), AtCurrent, 0.0, 0.01);
	});
	if (!TestEqual(TEXT("The reads raise nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerWorldTransformReadsAfterControlRigReadTest,
	"AI.ControlRigEditorSequencer.WorldTransformReads.AfterControlRigRead",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerWorldTransformReadsAfterControlRigReadTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::WorldTransformReads;
	const TPair<USkeletalMesh*, UObject*> MeshAndRig = LoadBasicControlsMeshAndRig();
	if (!MeshAndRig.Key)
	{
		AddWarning(TEXT("The BasicIKChain mesh and BasicControls_CtrlRig do not load; skipping"));
		return true;
	}
	FControlRigSequenceFixture Fixture(MeshAndRig.Key, FControlRigAssetStrongReference(MeshAndRig.Value));
	if (!TestTrue(TEXT("Fixture is open with the BasicControls Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	const FName Box(TEXT("Box"));
	if (!TestNotNull(TEXT("BasicControls_CtrlRig has a Box control"), Fixture.ControlRig->FindControl(Box)))
	{
		return false;
	}
	FBoundSkeletalCube Cube(Fixture, FTransform::Identity);
	if (!TestTrue(TEXT("A second actor is bound in the sequence"), Cube.IsValid()))
	{
		return false;
	}
	UMovieScene3DTransformSection* Section = AddTransformSection(Fixture, Cube.Binding.BindingID);
	if (!TestNotNull(TEXT("The actor has a Transform section"), Section))
	{
		return false;
	}
	KeyTransform(Fixture, Section, 0, FTransform(FVector(0.0, 0.0, 0.0)));
	KeyTransform(Fixture, Section, 30, FTransform(FVector(300.0, 0.0, 0.0)));

	ULevelSequence* Sequence = Fixture.Sequence.Get();
	UControlRig* ControlRig = Fixture.ControlRig;
	AActor* Actor = Cube.Actor.Get();
	const TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, Sequence, ControlRig, Box, Actor]()
	{
		UControlRigSequencerEditorLibrary::SetLocalControlRigTransform(Sequence, ControlRig, Box, FFrameNumber(0), FTransform(FVector(5.0, 0.0, 0.0)));
		UControlRigSequencerEditorLibrary::SetLocalControlRigTransform(Sequence, ControlRig, Box, FFrameNumber(30), FTransform(FVector(15.0, 0.0, 0.0)));
		if (!TestTrue(TEXT("Setting Box at frames 0 and 30 keys it"), HasKeyAt(Fixture, Box, 0) && HasKeyAt(Fixture, Box, 30)))
		{
			return;
		}
		WorldTransformReads::MovePlayhead(Fixture, 0);
		ULevelSequenceEditorBlueprintLibrary::ForceUpdate();
		TestEqual(TEXT("Before the Control Rig read the actor is at the current frame"), Actor->GetActorLocation().X, 0.0, 0.01);

		const double BoxAtThirty = UControlRigSequencerEditorLibrary::GetLocalControlRigTransform(Sequence, ControlRig, Box, FFrameNumber(30)).GetLocation().X;
		TestEqual(TEXT("A Control Rig read at frame 30 evaluates frame 30"), BoxAtThirty, 15.0, 0.01);
		const double AtCurrent = UControlRigSequencerEditorLibrary::GetActorWorldTransform(Sequence, Actor, FFrameNumber(0)).GetLocation().X;
		TestEqual(TEXT("A read at the current frame after a Control Rig read elsewhere returns the current pose"), AtCurrent, 0.0, 0.01);
	});
	if (!TestEqual(TEXT("The reads raise nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerWorldTransformReadsRestoreCurrentFrameTest,
	"AI.ControlRigEditorSequencer.WorldTransformReads.RestoreCurrentFrame",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerWorldTransformReadsRestoreCurrentFrameTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::WorldTransformReads;
	const TPair<USkeletalMesh*, UObject*> MeshAndRig = LoadBasicControlsMeshAndRig();
	if (!MeshAndRig.Key)
	{
		AddWarning(TEXT("The BasicIKChain mesh and BasicControls_CtrlRig do not load; skipping"));
		return true;
	}
	FControlRigSequenceFixture Fixture(MeshAndRig.Key, FControlRigAssetStrongReference(MeshAndRig.Value));
	if (!TestTrue(TEXT("Fixture is open with the BasicControls Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	const FName Box(TEXT("Box"));
	if (!TestNotNull(TEXT("BasicControls_CtrlRig has a Box control"), Fixture.ControlRig->FindControl(Box)))
	{
		return false;
	}
	FBoundSkeletalCube Cube(Fixture, FTransform::Identity);
	if (!TestTrue(TEXT("A second actor is bound in the sequence"), Cube.IsValid()))
	{
		return false;
	}
	UMovieScene3DTransformSection* Section = AddTransformSection(Fixture, Cube.Binding.BindingID);
	if (!TestNotNull(TEXT("The actor has a Transform section"), Section))
	{
		return false;
	}
	KeyTransform(Fixture, Section, 0, FTransform(FVector(0.0, 0.0, 0.0)));
	KeyTransform(Fixture, Section, 30, FTransform(FVector(300.0, 0.0, 0.0)));

	ULevelSequence* Sequence = Fixture.Sequence.Get();
	UControlRig* ControlRig = Fixture.ControlRig;
	ASkeletalMeshActor* Actor = Cube.Actor.Get();
	const TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, Sequence, ControlRig, Box, Actor]()
	{
		UControlRigSequencerEditorLibrary::SetLocalControlRigTransform(Sequence, ControlRig, Box, FFrameNumber(0), FTransform(FVector(5.0, 0.0, 0.0)));
		UControlRigSequencerEditorLibrary::SetLocalControlRigTransform(Sequence, ControlRig, Box, FFrameNumber(30), FTransform(FVector(15.0, 0.0, 0.0)));
		if (!TestTrue(TEXT("Setting Box at frames 0 and 30 keys it"), HasKeyAt(Fixture, Box, 0) && HasKeyAt(Fixture, Box, 30)))
		{
			return;
		}
		MovePlayhead(Fixture, 0);
		ULevelSequenceEditorBlueprintLibrary::ForceUpdate();

		const FRigElementKey BoxKey(Box, ERigElementType::Control);
		const double BoxLocalAtCurrent = ControlRig->GetHierarchy()->GetLocalTransform(BoxKey).GetLocation().X;
		const double BoxWorldAtThirty = UControlRigSequencerEditorLibrary::GetControlRigWorldTransform(Sequence, ControlRig, Box, FFrameNumber(30)).GetLocation().X;
		TestEqual(TEXT("After a Control Rig world read elsewhere the rig is back at the current frame"),
			ControlRig->GetHierarchy()->GetLocalTransform(BoxKey).GetLocation().X, BoxLocalAtCurrent, 0.01);
		const double BoxWorldAtCurrent = UControlRigSequencerEditorLibrary::GetControlRigWorldTransform(Sequence, ControlRig, Box, FFrameNumber(0)).GetLocation().X;
		TestEqual(TEXT("The Control Rig world read at frame 30 evaluates frame 30"), BoxWorldAtThirty - BoxWorldAtCurrent, 10.0, 0.01);

		const double MeshAtThirty = UControlRigSequencerEditorLibrary::GetSkeletalMeshComponentWorldTransform(Sequence, Actor->GetSkeletalMeshComponent(), FFrameNumber(30)).GetLocation().X;
		TestEqual(TEXT("The skeletal mesh read at frame 30 evaluates frame 30"), MeshAtThirty, 300.0, 0.01);
		TestEqual(TEXT("After the skeletal mesh read the actor is back at the current frame"), Actor->GetActorLocation().X, 0.0, 0.01);
	});
	if (!TestEqual(TEXT("The reads raise nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
