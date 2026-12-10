// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/AnimMixerSequenceParityFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ControlRig.h"
#include "ControlRigObjectBinding.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "Systems/MovieSceneRootMotionSystem.h"
#include "Sections/MovieSceneParameterSection.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"

namespace UE::MovieScene::Tests
{


/** How far the Control Rig test displaces its controls. Large enough to survive the pose tolerances. */
static constexpr double GControlRigDisplacement = 25.0;

/**
 * Puts a Control Rig on the same binding, which the mixer picks up as another pose producer.
 *
 * The rig instance belongs to the track rather than to the node, which is the whole reason the
 * mixer needs a description of its own for it.
 */
static bool AddControlRigLayer(FMixerSequenceFixture& Fixture, const TCHAR* RigClassPath, int32 RigRowIndex)
{
	UClass* RigClass = LoadClass<UControlRig>(nullptr, RigClassPath);
	if (!RigClass)
	{
		Fixture.FailureReason = TEXT("The Control Rig class could not be loaded.");
		return false;
	}

	UControlRig* ControlRig = NewObject<UControlRig>(Fixture.MovieScene, RigClass);
	if (!ControlRig)
	{
		Fixture.FailureReason = TEXT("A Control Rig instance could not be created.");
		return false;
	}

	ControlRig->Initialize();
	ControlRig->SetObjectBinding(MakeShared<FControlRigObjectBinding>());
	ControlRig->GetObjectBinding()->BindToObject(Fixture.Actor->GetSkeletalMeshComponent());
	ControlRig->SetBoneInitialTransformsFromSkeletalMeshComponent(Fixture.Actor->GetSkeletalMeshComponent(), true);
	ControlRig->Evaluate_AnyThread();

	// Added as a child of the mixer track rather than a track of its own. A standalone Control Rig
	// track resolves to its own animation target, which puts it in a separate mixer that never
	// reaches this mesh, so the rig would drive the mesh through its own evaluation instead.
	UMovieSceneControlRigParameterTrack* RigTrack = Cast<UMovieSceneControlRigParameterTrack>(
		Fixture.MixerTrack->AddChildTrack(Fixture.Binding, UMovieSceneControlRigParameterTrack::StaticClass(), RigRowIndex));
	if (!RigTrack)
	{
		Fixture.FailureReason = TEXT("The Control Rig track could not be added to the mixer track.");
		return false;
	}

	constexpr bool bOwnsControlRig = true;
	UMovieSceneSection* Section = RigTrack->CreateControlRigSection(FFrameNumber(0), ControlRig, bOwnsControlRig);
	if (!Section)
	{
		Fixture.FailureReason = TEXT("The Control Rig section could not be created.");
		return false;
	}

	Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(Fixture.TickResolution * 3)));

	// A rig left on its defaults passes the pose straight through, so the comparison would agree
	// on a pose the rig never touched. Displacing a control is what makes it deform the mesh.
	UMovieSceneControlRigParameterSection* RigSection = Cast<UMovieSceneControlRigParameterSection>(Section);
	if (!RigSection)
	{
		Fixture.FailureReason = TEXT("The Control Rig section was not of the expected type.");
		return false;
	}

	// Builds the section's parameters and the control-to-channel map together. Creating the
	// section alone leaves that map empty, and the control values then evaluate as unset.
	RigSection->RecreateWithThisControlRig(ControlRig, true);

	// Written through the channel proxy, which is where the section reads control values from.
	// The parameter curves are a separate view and writing only those leaves evaluation unmoved.
	// Asking for the proxy is also what fills in the control-to-channel map read below.
	TArrayView<FMovieSceneFloatChannel*> FloatChannels =
		RigSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();

	if (RigSection->ControlChannelMap.Num() == 0)
	{
		Fixture.FailureReason = TEXT("The Control Rig section exposed no controls to displace.");
		return false;
	}

	FName DisplacedControl = NAME_None;
	for (const TPair<FName, FChannelMapInfo>& Pair : RigSection->ControlChannelMap)
	{
		const int32 FirstChannel = Pair.Value.ChannelIndex;
		if (FirstChannel < 0 || FirstChannel + 2 >= FloatChannels.Num())
		{
			continue;
		}

		FloatChannels[FirstChannel]->SetDefault(GControlRigDisplacement);
		FloatChannels[FirstChannel + 2]->SetDefault(GControlRigDisplacement);
		DisplacedControl = Pair.Key;
	}

	if (DisplacedControl.IsNone())
	{
		Fixture.FailureReason = TEXT("No Control Rig control had channels to displace.");
		return false;
	}

	// A displacement that silently fails to take would leave the rig at its defaults, where it
	// passes the pose straight through and the comparison stops proving anything.
	const TOptional<FEulerTransform> Displaced =
		RigSection->EvaluateTransformParameter(FFrameTime(0), DisplacedControl);
	if (!Displaced.IsSet() || !FMath::IsNearlyEqual(Displaced->GetLocation().X, GControlRigDisplacement, 0.01))
	{
		Fixture.FailureReason = FString::Printf(
			TEXT("Displacing control %s did not take: the section evaluates it as %s."),
			*DisplacedControl.ToString(),
			Displaced.IsSet() ? *Displaced->GetLocation().ToString() : TEXT("unset"));
		return false;
	}

	return true;
}

} // namespace UE::MovieScene::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerSequenceParity_ControlRigLayer,
	"MovieScene.AnimMixer.SequenceParity.ControlRigLayer",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerSequenceParity_ControlRigLayer::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	// A Control Rig is the one producer whose rig instance the sequence owns rather than the graph,
	// so it is the one the anim op backend describes differently rather than merely re-hosting.
	// The mesh and rig are the mannequin content the other mixer tests in this project already use.
	static const TCHAR* MannequinMeshPath = TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny.SKM_Manny");
	static const TCHAR* MannequinRigPath = TEXT("/Game/Characters/Mannequins/Rigs/CR_Mannequin_Body.CR_Mannequin_Body_C");

	if (!LoadObject<USkeletalMesh>(nullptr, MannequinMeshPath) || !LoadClass<UControlRig>(nullptr, MannequinRigPath))
	{
		AddError(TEXT("The mannequin mesh and Control Rig this test compares could not be loaded."));
		return false;
	}

	FScopedAnimOpCVar RestoreCVar;

	// The mesh is what this compares, rather than the bake. A Control Rig track resolves to its own
	// animation target, and baking redirects only the mixer track's, so the bake never sees the rig.
	TArray<FTransform> TaskPose;
	TArray<FTransform> NodePose;
	{
		FMixerSequenceFixture Fixture;
		if (!Fixture.Setup(MannequinMeshPath))
		{
			AddError(Fixture.FailureReason);
			return false;
		}

		if (Fixture.AddAnimationLayer(MakeTestAnimSequence(Fixture.GetSkeleton(), 2.0f, 0), 0, 1.0f) == nullptr)
		{
			AddError(TEXT("The base animation layer could not be added."));
			return false;
		}

		if (!AddControlRigLayer(Fixture, MannequinRigPath, 1) || !Fixture.StartPlayer())
		{
			AddError(Fixture.FailureReason);
			return false;
		}

		TaskPose = Fixture.EvaluateOnceAndReadMeshPose(false);
		NodePose = Fixture.EvaluateOnceAndReadMeshPose(true);
		Fixture.Teardown();
	}

	if (TaskPose.Num() == 0 || TaskPose.Num() != NodePose.Num())
	{
		AddError(FString::Printf(
			TEXT("Read back %d bones against %d."), TaskPose.Num(), NodePose.Num()));
		return false;
	}

	// The animation layer alone poses the mesh, so agreeing on a pose the rig never reached would
	// prove nothing. The same sequence without the rig has to land somewhere different.
	{
		FMixerSequenceFixture BaseOnly;
		if (!BaseOnly.Setup(MannequinMeshPath)
			|| BaseOnly.AddAnimationLayer(MakeTestAnimSequence(BaseOnly.GetSkeleton(), 2.0f, 0), 0, 1.0f) == nullptr
			|| !BaseOnly.StartPlayer())
		{
			AddError(TEXT("The Control Rig comparison fixture could not be built."));
			return false;
		}

		const TArray<FTransform> BasePose = BaseOnly.EvaluateOnceAndReadMeshPose(false);

		bool bRigChangedThePose = BasePose.Num() != TaskPose.Num();
		for (int32 Bone = 0; !bRigChangedThePose && Bone < BasePose.Num(); ++Bone)
		{
			bRigChangedThePose =
				!BasePose[Bone].GetTranslation().Equals(TaskPose[Bone].GetTranslation(), GPositionTolerance)
				|| (1.0 - FMath::Abs(BasePose[Bone].GetRotation() | TaskPose[Bone].GetRotation())) > GRotationTolerance;
		}

		TestTrue(TEXT("The Control Rig actually changed the pose"), bRigChangedThePose);

		BaseOnly.Teardown();
	}

	for (int32 Bone = 0; Bone < TaskPose.Num(); ++Bone)
	{
		if (!TaskPose[Bone].GetTranslation().Equals(NodePose[Bone].GetTranslation(), GPositionTolerance))
		{
			AddError(FString::Printf(
				TEXT("Bone %d through the Control Rig: translation %s against %s."),
				Bone,
				*TaskPose[Bone].GetTranslation().ToString(),
				*NodePose[Bone].GetTranslation().ToString()));
			return false;
		}

		const double RotationError = 1.0 - FMath::Abs(TaskPose[Bone].GetRotation() | NodePose[Bone].GetRotation());
		if (RotationError > GRotationTolerance)
		{
			AddError(FString::Printf(
				TEXT("Bone %d through the Control Rig: rotation %s against %s."),
				Bone,
				*TaskPose[Bone].GetRotation().ToString(),
				*NodePose[Bone].GetRotation().ToString()));
			return false;
		}
	}

	return true;
}

/**
 * The same comparison with root motion routed to the root bone.
 *
 * This exercises the bracket the mixer puts around a Control Rig: the root is baked onto bone 0 of the
 * pose beneath the rig so the rig reads it, and taken off that pose again once the rig has run. The two
 * backends have to agree on what comes off that same pose.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerSequenceParity_ControlRigLayerWithRootMotion,
	"MovieScene.AnimMixer.SequenceParity.ControlRigLayerWithRootMotion",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerSequenceParity_ControlRigLayerWithRootMotion::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	static const TCHAR* MannequinMeshPath = TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny.SKM_Manny");
	static const TCHAR* MannequinRigPath = TEXT("/Game/Characters/Mannequins/Rigs/CR_Mannequin_Body.CR_Mannequin_Body_C");

	if (!LoadObject<USkeletalMesh>(nullptr, MannequinMeshPath) || !LoadClass<UControlRig>(nullptr, MannequinRigPath))
	{
		AddError(TEXT("The mannequin mesh and Control Rig this test compares could not be loaded."));
		return false;
	}

	FScopedAnimOpCVar RestoreCVar;

	// Far enough in that the test animation has moved the root well away from where it starts.
	constexpr int32 EvaluatedFrame = 15;

	TArray<FTransform> TaskPose;
	TArray<FTransform> NodePose;
	{
		FMixerSequenceFixture Fixture;
		if (!Fixture.Setup(MannequinMeshPath))
		{
			AddError(Fixture.FailureReason);
			return false;
		}

		UMovieSceneSkeletalAnimationSection* Base =
			Fixture.AddAnimationLayer(MakeTestAnimSequence(Fixture.GetSkeleton(), 2.0f, 0), 0, 1.0f);
		if (Base == nullptr)
		{
			AddError(TEXT("The base animation layer could not be added."));
			return false;
		}

		// The base provides the root motion, and the root bone destination is what makes the root
		// component space, which is the condition the bracket around the rig depends on.
		if (Base->GetOrCreateDecoration<UMovieSceneRootMotionSettingsDecoration>() == nullptr
			|| Fixture.AddRootMotionSection(EMovieSceneRootMotionDestination::RootBone) == nullptr)
		{
			AddError(TEXT("The root motion settings could not be added."));
			return false;
		}

		if (!AddControlRigLayer(Fixture, MannequinRigPath, 1) || !Fixture.StartPlayer())
		{
			AddError(Fixture.FailureReason);
			return false;
		}

		// A backend's first evaluation leaves the root where the animation starts, so each backend runs
		// one that is discarded before its pose is compared.
		Fixture.EvaluateAndReadMeshPose(false, EvaluatedFrame);
		TaskPose = Fixture.EvaluateAndReadMeshPose(false, EvaluatedFrame);
		Fixture.EvaluateAndReadMeshPose(true, EvaluatedFrame);
		NodePose = Fixture.EvaluateAndReadMeshPose(true, EvaluatedFrame);
		Fixture.Teardown();
	}

	if (TaskPose.Num() == 0 || TaskPose.Num() != NodePose.Num())
	{
		AddError(FString::Printf(
			TEXT("Read back %d bones against %d."), TaskPose.Num(), NodePose.Num()));
		return false;
	}

	// Two backends that both dropped the root would agree on an identity bone 0 and prove nothing.
	TestFalse(TEXT("The task backend's root carries motion"),
		TaskPose[0].GetTranslation().IsNearlyZero(GPositionTolerance)
		&& TaskPose[0].GetRotation().Equals(FQuat::Identity, GRotationTolerance));

	for (int32 Bone = 0; Bone < TaskPose.Num(); ++Bone)
	{
		if (!TaskPose[Bone].GetTranslation().Equals(NodePose[Bone].GetTranslation(), GPositionTolerance))
		{
			AddError(FString::Printf(
				TEXT("Bone %d through the Control Rig with root motion: translation %s against %s."),
				Bone,
				*TaskPose[Bone].GetTranslation().ToString(),
				*NodePose[Bone].GetTranslation().ToString()));
			return false;
		}

		const double RotationError = 1.0 - FMath::Abs(TaskPose[Bone].GetRotation() | NodePose[Bone].GetRotation());
		if (RotationError > GRotationTolerance)
		{
			AddError(FString::Printf(
				TEXT("Bone %d through the Control Rig with root motion: rotation %s against %s."),
				Bone,
				*TaskPose[Bone].GetRotation().ToString(),
				*NodePose[Bone].GetRotation().ToString()));
			return false;
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
