// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigSequencerEditorLibrary.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/SkeletalMeshComponent.h"
#include "ISequencer.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "Rigs/RigHierarchy.h"
#include "Tests/ControlRigEditorSequencerTestUtilities.h"
#include "Tools/ControlRigSnapSettings.h"

namespace UE::ControlRigEditor::Tests::WorldTransformCases
{
	bool IsNearlyEqual(const FTransform& InA, const FTransform& InB)
	{
		return InA.GetLocation().Equals(InB.GetLocation(), 0.1) && InA.GetRotation().Equals(InB.GetRotation(), 1.e-3) && InA.GetScale3D().Equals(InB.GetScale3D(), 1.e-3);
	}

	/** The first EulerTransform control of a rig, or none. */
	FName FirstEulerControl(UControlRig* InControlRig)
	{
		for (FRigControlElement* Control : InControlRig->GetAvailableControls())
		{
			if (InControlRig->GetHierarchy()->GetControlSettingsTopology(Control).ControlType == ERigControlType::EulerTransform)
			{
				return Control->GetFName();
			}
		}
		return NAME_None;
	}

	/** Sets a control's world transform at a frame and checks it reads back. */
	void ExpectWorldRoundTrip(FAutomationTestBase& InTest, const TCHAR* InLabel, ULevelSequence* InSequence, UControlRig* InControlRig, FName InControl, int32 InFrame, const FTransform& InTarget)
	{
		UControlRigSequencerEditorLibrary::SetControlRigWorldTransform(InSequence, InControlRig, InControl, FFrameNumber(InFrame), InTarget);
		const FTransform Read = UControlRigSequencerEditorLibrary::GetControlRigWorldTransform(InSequence, InControlRig, InControl, FFrameNumber(InFrame));
		if (!InTest.TestTrue(FString::Printf(TEXT("%s: the world transform set at frame %d reads back"), InLabel, InFrame), IsNearlyEqual(Read, InTarget)))
		{
			InTest.AddInfo(FString::Printf(TEXT("%s: expected %s, got %s"), InLabel, *InTarget.ToString(), *Read.ToString()));
		}
	}

	/** A bone's component-space reference pose, composing its parents' local reference poses. */
	FTransform GetComponentSpaceRefPose(const FReferenceSkeleton& InReferenceSkeleton, int32 InBoneIndex)
	{
		FTransform Result = FTransform::Identity;
		for (int32 BoneIndex = InBoneIndex; BoneIndex != INDEX_NONE; BoneIndex = InReferenceSkeleton.GetParentIndex(BoneIndex))
		{
			Result = Result * InReferenceSkeleton.GetRefBonePose()[BoneIndex];
		}
		return Result;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerLayeredRigWorldTransformsTest,
	"AI.ControlRigEditorSequencer.WorldTransformCases.LayeredRig",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerLayeredRigWorldTransformsTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::WorldTransformCases;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	FBoundSkeletalCube Cube(Fixture, FTransform(FRotator(0.0, 40.0, 0.0), FVector(-60.0, 30.0, 10.0)));
	UMovieSceneControlRigParameterTrack* Track = Cube.IsValid() ? Cast<UMovieSceneControlRigParameterTrack>(UControlRigSequencerEditorLibrary::FindOrCreateControlRigTrackFromReference(
		Fixture.World, Fixture.Sequence.Get(), FControlRigAssetStrongReference(TSubclassOf<UControlRig>(UFKControlRig::StaticClass())), Cube.Binding, true)) : nullptr;
	UControlRig* LayeredRig = Track ? Track->GetControlRig() : nullptr;
	const FName Control = LayeredRig ? FirstEulerControl(LayeredRig) : NAME_None;
	if (!TestTrue(TEXT("A layered FK Control Rig track is added"), LayeredRig && LayeredRig->IsAdditive() && !Control.IsNone()))
	{
		return false;
	}
	const TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, LayeredRig, Control]()
	{
		ExpectWorldRoundTrip(*this, TEXT("Layered rig"), Fixture.Sequence.Get(), LayeredRig, Control, 0, FTransform(FRotator(10.0, 20.0, 0.0), FVector(-50.0, 40.0, 30.0)));
		ExpectWorldRoundTrip(*this, TEXT("Layered rig"), Fixture.Sequence.Get(), LayeredRig, Control, 10, FTransform(FRotator(-15.0, 60.0, 5.0), FVector(-30.0, 20.0, 50.0)));
	});
	if (!TestEqual(TEXT("Layered world sets raise nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerOffsetMeshWorldTransformsTest,
	"AI.ControlRigEditorSequencer.WorldTransformCases.OffsetMesh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerOffsetMeshWorldTransformsTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::WorldTransformCases;
	FControlRigSequenceFixture Fixture;
	const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid() && Sequencer && Mesh))
	{
		return false;
	}

	// An actor whose skeletal mesh component is offset and turned from its root component.
	AActor* Actor = Fixture.World->SpawnActor<AActor>(FVector(40.0, -20.0, 0.0), FRotator(0.0, 25.0, 0.0));
	ON_SCOPE_EXIT
	{
		if (Actor)
		{
			Fixture.World->DestroyActor(Actor);
		}
	};
	USceneComponent* Root = NewObject<USceneComponent>(Actor, TEXT("Root"));
	Actor->SetRootComponent(Root);
	Root->SetMobility(EComponentMobility::Movable);
	Root->RegisterComponent();
	Actor->SetActorLocationAndRotation(FVector(40.0, -20.0, 0.0), FRotator(0.0, 25.0, 0.0));
	USkeletalMeshComponent* MeshComponent = NewObject<USkeletalMeshComponent>(Actor, TEXT("Mesh"));
	MeshComponent->SetSkeletalMeshAsset(Mesh);
	MeshComponent->SetupAttachment(Root);
	MeshComponent->SetRelativeTransform(FTransform(FRotator(0.0, 90.0, 0.0), FVector(50.0, 0.0, 10.0)));
	MeshComponent->RegisterComponent();
	Actor->AddInstanceComponent(MeshComponent);
	TArray<TWeakObjectPtr<AActor>> Actors;
	Actors.Add(Actor);
	const TArray<FGuid> Guids = Sequencer->AddActors(Actors, false);
	if (!TestEqual(TEXT("The offset actor is bound"), Guids.Num(), 1))
	{
		return false;
	}
	const FMovieSceneBindingProxy Binding(Guids[0], Fixture.Sequence.Get());
	UMovieSceneControlRigParameterTrack* Track = Cast<UMovieSceneControlRigParameterTrack>(UControlRigSequencerEditorLibrary::FindOrCreateControlRigTrackFromReference(
		Fixture.World, Fixture.Sequence.Get(), FControlRigAssetStrongReference(TSubclassOf<UControlRig>(UFKControlRig::StaticClass())), Binding));
	UControlRig* ControlRig = Track ? Track->GetControlRig() : nullptr;
	const FName Control = ControlRig ? FirstEulerControl(ControlRig) : NAME_None;
	if (!TestTrue(TEXT("The offset actor has an FK Control Rig track"), ControlRig && !Control.IsNone()))
	{
		return false;
	}

	FBoundSkeletalCube Target(Fixture, FTransform(FRotator(20.0, -40.0, 10.0), FVector(-30.0, 70.0, 45.0)));
	if (!TestTrue(TEXT("The snap target is bound"), Target.IsValid()))
	{
		return false;
	}

	const TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, ControlRig, Control, MeshComponent, &Target]()
	{
		const TArray<FTransform> ComponentWorld = UControlRigSequencerEditorLibrary::GetSkeletalMeshComponentWorldTransforms(Fixture.Sequence.Get(), MeshComponent, { FFrameNumber(0) });
		TestTrue(TEXT("The skeletal mesh component's world transform includes its offset"), ComponentWorld.Num() == 1 && IsNearlyEqual(ComponentWorld[0], MeshComponent->GetComponentTransform()));
		ExpectWorldRoundTrip(*this, TEXT("Offset mesh"), Fixture.Sequence.Get(), ControlRig, Control, 0, FTransform(FRotator(10.0, 20.0, 0.0), FVector(80.0, 10.0, 30.0)));
		ExpectWorldRoundTrip(*this, TEXT("Offset mesh"), Fixture.Sequence.Get(), ControlRig, Control, 10, FTransform(FRotator(-15.0, 60.0, 5.0), FVector(60.0, 40.0, 20.0)));

		FControlRigSnapperSelection Children;
		FControlRigForWorldTransforms& ChildRig = Children.ControlRigs.AddDefaulted_GetRef();
		ChildRig.ControlRig = ControlRig;
		ChildRig.ControlNames = { Control };
		FControlRigSnapperSelection Parent;
		Parent.Actors.AddDefaulted_GetRef().Actor = Target.Actor.Get();
		UControlRigSnapSettings* Settings = NewObject<UControlRigSnapSettings>();
		Settings->bSnapPosition = true;
		Settings->bSnapRotation = true;
		Settings->BakingKeySettings = EBakingKeySettings::AllFrames;
		TestTrue(TEXT("Offset mesh: snapping succeeds"), UControlRigSequencerEditorLibrary::SnapControlRig(Fixture.Sequence.Get(), FFrameNumber(0), FFrameNumber(10), Children, Parent, Settings));
		const FTransform TargetWorld = Target.Actor->GetActorTransform();
		for (const int32 Frame : { 0, 5, 10 })
		{
			const FTransform Snapped = UControlRigSequencerEditorLibrary::GetControlRigWorldTransform(Fixture.Sequence.Get(), ControlRig, Control, FFrameNumber(Frame));
			if (!TestTrue(FString::Printf(TEXT("Offset mesh: the snapped control matches the target at frame %d"), Frame),
				Snapped.GetLocation().Equals(TargetWorld.GetLocation(), 0.1) && Snapped.GetRotation().Equals(TargetWorld.GetRotation(), 1.e-3)))
			{
				AddInfo(FString::Printf(TEXT("Target %s, control %s"), *TargetWorld.ToString(), *Snapped.ToString()));
			}
		}
	});
	if (!TestEqual(TEXT("Offset mesh world sets raise nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerSocketWorldTransformsTest,
	"AI.ControlRigEditorSequencer.WorldTransformCases.Sockets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerSocketWorldTransformsTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::WorldTransformCases;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	USkeletalMeshComponent* MeshComponent = Fixture.Actor->GetSkeletalMeshComponent();
	const FReferenceSkeleton& ReferenceSkeleton = MeshComponent->GetSkeletalMeshAsset()->GetRefSkeleton();
	const int32 BoneIndex = ReferenceSkeleton.GetNum() - 1;
	const FName Bone = ReferenceSkeleton.GetBoneName(BoneIndex);
	UMovieScene3DTransformSection* ActorSection = AddTransformSection(Fixture, Fixture.Binding.BindingID);
	if (!TestNotNull(TEXT("The fixture actor has a Transform section"), ActorSection))
	{
		return false;
	}
	const TArray<int32> KeyFrames = { 0, 10 };
	const TArray<FTransform> ActorWorld = { FTransform(FRotator(0.0, 0.0, 0.0), FVector(0.0, 0.0, 0.0)), FTransform(FRotator(0.0, 90.0, 20.0), FVector(100.0, 50.0, 30.0)) };
	for (int32 Index = 0; Index < KeyFrames.Num(); ++Index)
	{
		KeyTransform(Fixture, ActorSection, KeyFrames[Index], ActorWorld[Index]);
	}

	const TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, MeshComponent, &ReferenceSkeleton, BoneIndex, Bone, &KeyFrames, &ActorWorld]()
	{
		const TArray<FTransform> BoneWorld = UControlRigSequencerEditorLibrary::GetSkeletalMeshComponentWorldTransforms(Fixture.Sequence.Get(), MeshComponent,
			{ FFrameNumber(KeyFrames[0]), FFrameNumber(KeyFrames[1]) }, EMovieSceneTimeUnit::DisplayRate, Bone);
		const FTransform BoneInComponent = GetComponentSpaceRefPose(ReferenceSkeleton, BoneIndex);
		for (int32 Index = 0; Index < KeyFrames.Num() && BoneWorld.IsValidIndex(Index); ++Index)
		{
			const FTransform Expected = BoneInComponent * ActorWorld[Index];
			if (!TestTrue(FString::Printf(TEXT("The bone's world transform at frame %d follows the keyed actor"), KeyFrames[Index]), IsNearlyEqual(BoneWorld[Index], Expected)))
			{
				AddInfo(FString::Printf(TEXT("Bone %s expected %s, got %s"), *Bone.ToString(), *Expected.ToString(), *BoneWorld[Index].ToString()));
			}
		}
		TestEqual(TEXT("One transform per frame"), BoneWorld.Num(), KeyFrames.Num());
	});
	if (!TestEqual(TEXT("Socket reads raise nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerSnapWorldTransformsTest,
	"AI.ControlRigEditorSequencer.WorldTransformCases.Snap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerSnapWorldTransformsTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::WorldTransformCases;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	FBoundSkeletalCube Target(Fixture, FTransform(FVector(100.0, 0.0, 0.0)));
	UMovieScene3DTransformSection* TargetSection = Target.IsValid() ? AddTransformSection(Fixture, Target.Binding.BindingID) : nullptr;
	if (!TestNotNull(TEXT("The snap target is bound with a Transform section"), TargetSection))
	{
		return false;
	}
	KeyTransform(Fixture, TargetSection, 0, FTransform(FRotator(0.0, 0.0, 0.0), FVector(100.0, 0.0, 20.0)));
	KeyTransform(Fixture, TargetSection, 10, FTransform(FRotator(30.0, 90.0, 0.0), FVector(160.0, 60.0, 50.0)));

	const TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, &Target]()
	{
		FControlRigSnapperSelection Children;
		FControlRigForWorldTransforms& ChildRig = Children.ControlRigs.AddDefaulted_GetRef();
		ChildRig.ControlRig = Fixture.ControlRig;
		ChildRig.ControlNames = { Fixture.ControlName };
		FControlRigSnapperSelection Parent;
		Parent.Actors.AddDefaulted_GetRef().Actor = Target.Actor.Get();
		UControlRigSnapSettings* Settings = NewObject<UControlRigSnapSettings>();
		Settings->bSnapPosition = true;
		Settings->bSnapRotation = true;
		Settings->BakingKeySettings = EBakingKeySettings::AllFrames;
		TestTrue(TEXT("Snapping succeeds"), UControlRigSequencerEditorLibrary::SnapControlRig(Fixture.Sequence.Get(), FFrameNumber(0), FFrameNumber(10), Children, Parent, Settings));
		for (const int32 Frame : { 0, 5, 10 })
		{
			const FTransform Control = UControlRigSequencerEditorLibrary::GetControlRigWorldTransform(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, FFrameNumber(Frame));
			const FTransform TargetWorld = UControlRigSequencerEditorLibrary::GetActorWorldTransform(Fixture.Sequence.Get(), Target.Actor.Get(), FFrameNumber(Frame));
			if (!TestTrue(FString::Printf(TEXT("The snapped control matches the moving target at frame %d"), Frame),
				Control.GetLocation().Equals(TargetWorld.GetLocation(), 0.1) && Control.GetRotation().Equals(TargetWorld.GetRotation(), 1.e-3)))
			{
				AddInfo(FString::Printf(TEXT("Target %s, control %s"), *TargetWorld.ToString(), *Control.ToString()));
			}
		}
	});
	if (!TestEqual(TEXT("Snapping raises nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerBatchGlobalTransformsTest,
	"AI.ControlRigEditorSequencer.WorldTransformCases.BatchGlobal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerBatchGlobalTransformsTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::WorldTransformCases;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	const TArray<FFrameNumber> Frames = { FFrameNumber(0), FFrameNumber(10) };
	FArrayOfRigControlTransforms Controls;
	Controls.ControlName = Fixture.ControlName;
	Controls.Transforms = { FTransform(FRotator(10.0, 20.0, 30.0), FVector(5.0, -10.0, 15.0)), FTransform(FRotator(-25.0, 70.0, 0.0), FVector(-20.0, 30.0, 40.0)) };

	const TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, &Frames, &Controls]()
	{
		TestTrue(TEXT("Setting global transforms succeeds"), UControlRigSequencerEditorLibrary::BatchSetControlTransforms(Fixture.Sequence.Get(), Fixture.ControlRig, { Controls }, Frames, EControlRigTransformSpace::Global));
		const TArray<FArrayOfRigControlTransforms> Read = UControlRigSequencerEditorLibrary::BatchGetControlTransforms(Fixture.Sequence.Get(), Fixture.ControlRig, { Fixture.ControlName }, Frames, EControlRigTransformSpace::Global);
		const TArray<FTransform> World = UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, Frames);
		const FTransform ComponentWorld = Fixture.Actor->GetSkeletalMeshComponent()->GetComponentTransform();
		for (int32 Index = 0; Index < Frames.Num(); ++Index)
		{
			const bool bRead = Read.Num() == 1 && Read[0].Transforms.IsValidIndex(Index);
			if (!TestTrue(FString::Printf(TEXT("The global transform set at frame %d reads back"), Frames[Index].Value), bRead && IsNearlyEqual(Read[0].Transforms[Index], Controls.Transforms[Index])))
			{
				AddInfo(FString::Printf(TEXT("Expected %s, got %s"), *Controls.Transforms[Index].ToString(), bRead ? *Read[0].Transforms[Index].ToString() : TEXT("nothing")));
			}
			TestTrue(FString::Printf(TEXT("The world transform at frame %d is the global transform in the component"), Frames[Index].Value),
				World.IsValidIndex(Index) && IsNearlyEqual(World[Index], Controls.Transforms[Index] * ComponentWorld));
		}
	});
	if (!TestEqual(TEXT("Batch global sets raise nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
