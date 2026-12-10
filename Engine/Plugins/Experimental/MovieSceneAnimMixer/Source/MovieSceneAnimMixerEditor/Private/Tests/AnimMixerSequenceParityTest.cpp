// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/AnimMixerSequenceParityFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "MovieSceneAnimationMaskDecoration.h"
#include "MovieSceneAnimMixerMaskSection.h"
#include "MovieSceneAnimationMixerLayer.h"
#include "Animation/AnimSequence.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "EntitySystem/MovieSceneEntitySystemTask.h"
#include "AnimMixerNodes/MovieSceneSequencerPlayerNode.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Systems/MovieSceneMixedSkeletalAnimationSystem.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tests/AnimMixerParityTestNotify.h"

namespace UE::MovieScene::Tests
{

/** The mannequin the other mixer tests in this project use, and a mask authored against its skeleton. */
static const TCHAR* GMaskedMeshPath = TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny.SKM_Manny");
static const TCHAR* GUpperBodyMaskPath = TEXT("/Game/Tests/AnimMixer/BM_UpperBody.BM_UpperBody");

/**
 * Masks a mixer layer with an authored blend mask.
 *
 * A mask is a decoration on the layer rather than a section on the track, which is why this reaches
 * for the layer rather than adding another row.
 */
static bool AddMaskToLayer(FMixerSequenceFixture& Fixture, int32 RowIndex, UObject* BlendMask)
{
	UMovieSceneAnimationMixerLayer* Layer = Fixture.MixerTrack->GetOrCreateLayer(RowIndex);
	if (!Layer)
	{
		Fixture.FailureReason = TEXT("The mixer track produced no layer to mask.");
		return false;
	}

	UMovieSceneAnimationMaskDecoration* MaskDecoration =
		Layer->GetOrCreateDecoration<UMovieSceneAnimationMaskDecoration>();
	if (!MaskDecoration)
	{
		Fixture.FailureReason = TEXT("The layer would not take a mask decoration.");
		return false;
	}

	UMovieSceneAnimMixerMaskSection* MaskSection =
		Cast<UMovieSceneAnimMixerMaskSection>(MaskDecoration->CreateNewSection());
	if (!MaskSection)
	{
		Fixture.FailureReason = TEXT("The mask decoration produced no section.");
		return false;
	}

	MaskSection->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(Fixture.TickResolution * 3)));
	MaskDecoration->AddSection(MaskSection);
	MaskSection->SetBlendMask(BlendMask);
	MaskSection->SetAnimMixerLayer(Layer);

	return true;
}

static const FName GMixerParityNotifyName(TEXT("MixerParityNotify"));

/**
 * Adds a counting notify partway through an animation, so an evaluation crossing it has one to fire.
 *
 * A notify with only a name is delivered by name to the anim instance's blueprint, which a test has
 * no way to observe. An object notify is called directly, so it can count itself.
 */
static void AddNotifyAt(UAnimSequence* Sequence, float TimeSeconds)
{
	FAnimNotifyEvent Notify;
	Notify.NotifyName = GMixerParityNotifyName;
	Notify.TriggerTimeOffset = 0.0f;
	Notify.Notify = NewObject<UAnimMixerParityTestNotify>(Sequence);

	// Linking is what binds the event to the sequence. Setting the time alone leaves it unattached,
	// and the sequence then reports no notifies for any window.
	Notify.Link(Sequence, TimeSeconds);
	Notify.SetTime(TimeSeconds);

	Sequence->Notifies.Add(Notify);
	Sequence->RefreshCacheData();
}
/**
 * Builds a mirror table that maps every bone to itself across an axis.
 *
 * A real table pairs left and right bones by name, which the test skeleton has none of. Mapping
 * each bone to itself still exercises the whole mirroring path and flips the pose about the axis,
 * which is what the comparison needs: a result that is definitely not the unmirrored pose.
 */
static UMirrorDataTable* MakeTestMirrorTable(USkeleton* Skeleton)
{
	UMirrorDataTable* Table = NewObject<UMirrorDataTable>(GetTransientPackage(), NAME_None, RF_Transient);
	Table->RowStruct = FMirrorTableRow::StaticStruct();
	Table->Skeleton = Skeleton;
	Table->MirrorAxis = EAxis::X;

	const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
	for (int32 BoneIndex = 0; BoneIndex < RefSkeleton.GetNum(); ++BoneIndex)
	{
		const FName BoneName = RefSkeleton.GetBoneName(BoneIndex);

		FMirrorTableRow Row(BoneName, BoneName, EMirrorRowType::Bone, true);
		Table->AddRow(BoneName, Row);
	}

	// Imports build the cached mirror arrays on load. A table made here has to do it explicitly, or
	// the mirroring op finds no bone mappings and quietly passes the pose through unchanged.
	Table->PostLoad();

	return Table;
}

} // namespace UE::MovieScene::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerSequenceParity_MaskedLayerOnCharacter,
	"MovieScene.AnimMixer.SequenceParity.MaskedLayerOnCharacter",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerSequenceParity_MaskedLayerOnCharacter::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	// An authored mask is bound to the skeleton it was made against, so this uses the mannequin rather
	// than the engine mesh the other sequence tests build their own animations on.
	UObject* BlendMask = LoadObject<UObject>(nullptr, GUpperBodyMaskPath);
	if (!BlendMask || !LoadObject<USkeletalMesh>(nullptr, GMaskedMeshPath))
	{
		AddError(TEXT("The mannequin mesh and blend mask this test compares could not be loaded."));
		return false;
	}

	FScopedAnimOpCVar RestoreCVar;

	constexpr int32 NumSamples = 5;

	TArray<AnimMixerBakeEvaluation::FBakeResult> TaskRun;
	TArray<AnimMixerBakeEvaluation::FBakeResult> NodeRun;
	{
		FMixerSequenceFixture Fixture;
		if (!Fixture.Setup(GMaskedMeshPath))
		{
			AddError(Fixture.FailureReason);
			return false;
		}

		USkeleton* Skeleton = Fixture.GetSkeleton();
		if (Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 0), 0, 1.0f) == nullptr
			|| Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 1), 1, 1.0f) == nullptr)
		{
			AddError(TEXT("The masked layer fixture could not be built."));
			return false;
		}

		if (!AddMaskToLayer(Fixture, 1, BlendMask) || !Fixture.StartPlayer())
		{
			AddError(Fixture.FailureReason);
			return false;
		}

		TaskRun = Fixture.Bake(false, NumSamples);
		NodeRun = Fixture.Bake(true, NumSamples);
		Fixture.Teardown();
	}

	// A mask that reached neither backend would leave both blending the whole pose, which agrees
	// with itself. The same two layers unmasked have to come out somewhere different.
	{
		FMixerSequenceFixture Unmasked;
		if (!Unmasked.Setup(GMaskedMeshPath))
		{
			AddError(Unmasked.FailureReason);
			return false;
		}

		USkeleton* Skeleton = Unmasked.GetSkeleton();
		if (Unmasked.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 0), 0, 1.0f) == nullptr
			|| Unmasked.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 1), 1, 1.0f) == nullptr
			|| !Unmasked.StartPlayer())
		{
			AddError(TEXT("The unmasked comparison fixture could not be built."));
			return false;
		}

		const TArray<AnimMixerBakeEvaluation::FBakeResult> UnmaskedRun = Unmasked.Bake(false, NumSamples);

		TestTrue(TEXT("The mask actually changed what the layer blend produced"),
			MeasureLargestDelta(UnmaskedRun, TaskRun) > GPositionTolerance);

		Unmasked.Teardown();
	}

	CompareBakedRuns(*this, TaskRun, NodeRun, TEXT("MaskedLayerOnCharacter"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerSequenceParity_Notifies,
	"MovieScene.AnimMixer.SequenceParity.Notifies",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerSequenceParity_Notifies::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	// The mixer harvests a section's notifies itself and dispatches them with the section's resolved
	// weight. The sampling operation the anim op backend runs can emit the same notifies again, so
	// firing every notify twice is a live risk on the new backend, as is losing them outright.
	FScopedAnimOpCVar RestoreCVar;

	auto CountFirings = [this](bool bUseAnimOps) -> int32
	{
		FMixerSequenceFixture Fixture;
		if (!Fixture.Setup())
		{
			AddError(Fixture.FailureReason);
			return -1;
		}

		UAnimSequence* Animation = MakeTestAnimSequence(Fixture.GetSkeleton(), 2.0f, 0);
		AddNotifyAt(Animation, 0.2f);

		if (Fixture.AddAnimationLayer(Animation, 0, 1.0f) == nullptr || !Fixture.StartPlayer())
		{
			AddError(TEXT("The notify fixture could not be built."));
			return -1;
		}

		UAnimMixerParityTestNotify::NumFired = 0;

		// Advanced a frame at a time so the evaluation window crosses the notify, which is what a
		// notify is looked up against. Jumping straight to the far side finds nothing.
		for (int32 Frame = 0; Frame < 12; ++Frame)
		{
			Fixture.EvaluateRangeAndReadMeshPose(bUseAnimOps, Frame);
		}

		const int32 NumFired = UAnimMixerParityTestNotify::NumFired;
		Fixture.Teardown();
		return NumFired;
	};

	const int32 TaskFirings = CountFirings(false);
	const int32 NodeFirings = CountFirings(true);

	if (TaskFirings < 0 || NodeFirings < 0)
	{
		return false;
	}

	// Zero against zero would agree without either backend having delivered anything.
	TestTrue(
		FString::Printf(TEXT("The notify reached the character at all (task backend fired %d)"), TaskFirings),
		TaskFirings > 0);

	TestEqual(
		FString::Printf(TEXT("Both backends fired the notify the same number of times (task %d)"), TaskFirings),
		NodeFirings, TaskFirings);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerSequenceParity_SingleSection,
	"MovieScene.AnimMixer.SequenceParity.SingleSection",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerSequenceParity_SingleSection::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	FScopedAnimOpCVar RestoreCVar;

	// The simplest arrangement there is. Everything else layers onto this, so a difference here is a
	// difference in how a single contribution is sampled rather than in how contributions combine.
	FMixerSequenceFixture Fixture;
	if (!Fixture.Setup())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	constexpr int32 NumSamples = 5;

	if (Fixture.AddAnimationLayer(MakeTestAnimSequence(Fixture.GetSkeleton(), 2.0f, 0), 0, 1.0f) == nullptr
		|| !Fixture.StartPlayer())
	{
		AddError(TEXT("The single section fixture could not be built."));
		return false;
	}

	const TArray<AnimMixerBakeEvaluation::FBakeResult> TaskRun = Fixture.Bake(false, NumSamples);
	const TArray<AnimMixerBakeEvaluation::FBakeResult> NodeRun = Fixture.Bake(true, NumSamples);

	CompareBakedRuns(*this, TaskRun, NodeRun, TEXT("SingleSection"));

	Fixture.Teardown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerSequenceParity_AnimInstanceTargetMesh,
	"MovieScene.AnimMixer.SequenceParity.AnimInstanceTargetMesh",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerSequenceParity_AnimInstanceTargetMesh::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	FScopedAnimOpCVar RestoreCVar;

	FMixerSequenceFixture Fixture;
	if (!Fixture.Setup())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	// Everything else compares what the mixer produced. This compares what actually landed on the
	// mesh, through the anim instance takeover, which is the half a bake cannot see.
	USkeleton* Skeleton = Fixture.GetSkeleton();
	const bool bAdded =
		Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 0), 0, 1.0f) != nullptr
		&& Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 1), 1, 0.25f) != nullptr;

	if (!bAdded || !Fixture.StartPlayer())
	{
		AddError(TEXT("The anim instance fixture could not be built."));
		return false;
	}

	const TArray<FTransform> TaskPose = Fixture.EvaluateOnceAndReadMeshPose(false);
	const TArray<FTransform> NodePose = Fixture.EvaluateOnceAndReadMeshPose(true);

	if (TaskPose.Num() == 0 || TaskPose.Num() != NodePose.Num())
	{
		AddError(FString::Printf(
			TEXT("Read back %d bones against %d."), TaskPose.Num(), NodePose.Num()));
		return false;
	}

	const bool bAnyBoneMoved =
		PoseDiffersFromReferencePose(Fixture.Actor->GetSkeletalMeshComponent(), TaskPose);

	for (int32 Bone = 0; Bone < TaskPose.Num(); ++Bone)
	{
		if (!TaskPose[Bone].GetTranslation().Equals(NodePose[Bone].GetTranslation(), GPositionTolerance))
		{
			AddError(FString::Printf(
				TEXT("Bone %d on the mesh: translation %s against %s."),
				Bone,
				*TaskPose[Bone].GetTranslation().ToString(),
				*NodePose[Bone].GetTranslation().ToString()));
			return false;
		}

		const double RotationError = 1.0 - FMath::Abs(TaskPose[Bone].GetRotation() | NodePose[Bone].GetRotation());
		if (RotationError > GRotationTolerance)
		{
			AddError(FString::Printf(
				TEXT("Bone %d on the mesh: rotation %s against %s."),
				Bone,
				*TaskPose[Bone].GetRotation().ToString(),
				*NodePose[Bone].GetRotation().ToString()));
			return false;
		}
	}

	// A mesh sitting at its reference pose would compare equal against itself and prove nothing.
	TestTrue(TEXT("The sequence actually posed the mesh"), bAnyBoneMoved);

	Fixture.Teardown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerSequenceParity_AnimInstanceTargetMeshOverTime,
	"MovieScene.AnimMixer.SequenceParity.AnimInstanceTargetMeshOverTime",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerSequenceParity_AnimInstanceTargetMeshOverTime::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	FScopedAnimOpCVar RestoreCVar;

	FMixerSequenceFixture Fixture;
	if (!Fixture.Setup())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	// A run of frames rather than one. Anything the backends carry between evaluations -
	// accumulated root motion, loop boundaries, the state a transition builds up - only
	// diverges once time has advanced, so a single frame cannot see it.
	USkeleton* Skeleton = Fixture.GetSkeleton();
	const bool bAdded =
		Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 0), 0, 1.0f) != nullptr
		&& Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 1), 1, 0.5f) != nullptr;

	if (!bAdded || !Fixture.StartPlayer())
	{
		AddError(TEXT("The anim instance fixture could not be built."));
		return false;
	}

	const TArray<int32> Frames = { 0, 5, 10, 15, 20, 25 };

	TArray<TArray<FTransform>> TaskRun;
	TArray<TArray<FTransform>> NodeRun;
	for (int32 Frame : Frames)
	{
		TaskRun.Add(Fixture.EvaluateAndReadMeshPose(false, Frame));
	}
	for (int32 Frame : Frames)
	{
		NodeRun.Add(Fixture.EvaluateAndReadMeshPose(true, Frame));
	}

	// A mesh that never moved across the run would compare equal against the other backend
	// at every frame and report parity without anything having been evaluated.
	double LargestMovement = 0.0;
	for (int32 Index = 1; Index < TaskRun.Num(); ++Index)
	{
		if (TaskRun[Index].Num() != TaskRun[0].Num())
		{
			continue;
		}

		for (int32 Bone = 0; Bone < TaskRun[0].Num(); ++Bone)
		{
			LargestMovement = FMath::Max(LargestMovement,
				(TaskRun[Index][Bone].GetTranslation() - TaskRun[0][Bone].GetTranslation()).Size());
		}
	}

	TestTrue(
		TEXT("The mesh moved over the run of frames"),
		LargestMovement > GPositionTolerance);

	for (int32 Index = 0; Index < Frames.Num(); ++Index)
	{
		if (TaskRun[Index].Num() == 0 || TaskRun[Index].Num() != NodeRun[Index].Num())
		{
			AddError(FString::Printf(
				TEXT("Frame %d read back %d bones against %d."),
				Frames[Index], TaskRun[Index].Num(), NodeRun[Index].Num()));
			return false;
		}

		for (int32 Bone = 0; Bone < TaskRun[Index].Num(); ++Bone)
		{
			const FVector TaskTranslation = TaskRun[Index][Bone].GetTranslation();
			const FVector NodeTranslation = NodeRun[Index][Bone].GetTranslation();

			if (!TaskTranslation.Equals(NodeTranslation, GPositionTolerance))
			{
				AddError(FString::Printf(
					TEXT("Frame %d, bone %d: translation %s against %s."),
					Frames[Index], Bone, *TaskTranslation.ToString(), *NodeTranslation.ToString()));
				return false;
			}
		}
	}

	Fixture.Teardown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerSequenceParity_AdditiveLayer,
	"MovieScene.AnimMixer.SequenceParity.AdditiveLayer",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerSequenceParity_AdditiveLayer::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	FScopedAnimOpCVar RestoreCVar;

	FMixerSequenceFixture Fixture;
	if (!Fixture.Setup())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	// An additive layer is applied onto what is beneath rather than blended with it, which is a
	// different operation in both backends and the one case the shape tests could only count.
	// Additive without root motion of its own, which is what additive content actually is: an offset
	// layered onto a pose, not a second source of travel. Root motion under an additive is covered
	// separately, because the two backends combine the root differently there.
	USkeleton* Skeleton = Fixture.GetSkeleton();
	UAnimSequence* AdditiveAnim = MakeTestAnimSequence(
		Skeleton, 2.0f, 1, /*bAdditive*/ true, /*bEnableRootMotion*/ false);

	if (!AdditiveAnim || !AdditiveAnim->IsValidAdditive())
	{
		AddError(TEXT("The additive animation was not built as an additive, so this would compare two absolute layers."));
		return false;
	}

	// On the same layer as what it adds to. An additive section on a layer of its own is blended
	// between layers instead, which never reaches the apply-additive operation at all.
	const bool bAdded =
		Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 0), 0, 1.0f) != nullptr
		&& Fixture.AddAnimationLayer(AdditiveAnim, 0, 0.75f) != nullptr;

	if (!bAdded || !Fixture.StartPlayer())
	{
		AddError(TEXT("The additive fixture could not be built."));
		return false;
	}

	constexpr int32 NumSamples = 8;
	const TArray<AnimMixerBakeEvaluation::FBakeResult> TaskRun = Fixture.Bake(false, NumSamples);
	const TArray<AnimMixerBakeEvaluation::FBakeResult> NodeRun = Fixture.Bake(true, NumSamples);

	// An additive section that never reached the arrangement would leave both backends evaluating
	// the layer beneath on its own, which agrees with itself and proves nothing about additives.
	{
		FMixerSequenceFixture WithoutAdditive;
		if (!WithoutAdditive.Setup()
			|| WithoutAdditive.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 0), 0, 1.0f) == nullptr
			|| !WithoutAdditive.StartPlayer())
		{
			AddError(TEXT("The comparison fixture without the additive could not be built."));
			return false;
		}

		const TArray<AnimMixerBakeEvaluation::FBakeResult> BaseOnlyRun = WithoutAdditive.Bake(false, NumSamples);

		const double AdditiveContribution = MeasureLargestDelta(TaskRun, BaseOnlyRun);
		TestTrue(
			TEXT("The additive section actually changed the pose"),
			AdditiveContribution > GPositionTolerance);

		WithoutAdditive.Teardown();
	}

	CompareBakedRuns(*this, TaskRun, NodeRun, TEXT("AdditiveLayer"));

	Fixture.Teardown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerSequenceParity_RootMotionDestinations,
	"MovieScene.AnimMixer.SequenceParity.RootMotionDestinations",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerSequenceParity_RootMotionDestinations::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	FScopedAnimOpCVar RestoreCVar;

	// Where the motion is sent changes what reaches the mesh, so each destination is its own
	// lowering to compare rather than a variation of one. Actor is covered separately, by reading
	// the actor rather than the pose.
	const TArray<TTuple<EMovieSceneRootMotionDestination, FString>> Destinations =
	{
		MakeTuple(EMovieSceneRootMotionDestination::RootBone,  FString(TEXT("root bone"))),
		MakeTuple(EMovieSceneRootMotionDestination::Discard,   FString(TEXT("discard"))),
		MakeTuple(EMovieSceneRootMotionDestination::Component, FString(TEXT("component"))),
		MakeTuple(EMovieSceneRootMotionDestination::Attribute, FString(TEXT("attribute"))),
	};

	constexpr int32 SampleFrame = 20;

	// Root motion is stateful: storing it moves the component and re-bases the actor transform the
	// next evaluation converts against. Running both backends over one fixture would compare the
	// second against state the first left behind, so each gets a fixture of its own.
	auto PoseForBackend = [this, SampleFrame](
		EMovieSceneRootMotionDestination Destination, bool bUseAnimOps, TArray<FTransform>& OutPose,
		bool* OutDiffersFromRefPose = nullptr) -> bool
	{
		FMixerSequenceFixture Fixture;
		if (!Fixture.Setup())
		{
			AddError(Fixture.FailureReason);
			return false;
		}

		const bool bBuilt =
			Fixture.AddAnimationLayer(MakeTestAnimSequence(Fixture.GetSkeleton(), 2.0f, 0), 0, 1.0f) != nullptr
			&& Fixture.AddRootMotionSection(Destination) != nullptr;

		if (!bBuilt || !Fixture.StartPlayer())
		{
			return false;
		}

		OutPose = Fixture.EvaluateAndReadMeshPose(bUseAnimOps, SampleFrame);

		// Read while the component is alive; the fixture is torn down before the caller compares.
		if (OutDiffersFromRefPose)
		{
			*OutDiffersFromRefPose =
				PoseDiffersFromReferencePose(Fixture.Actor->GetSkeletalMeshComponent(), OutPose);
		}

		Fixture.Teardown();
		return OutPose.Num() > 0;
	};

	for (const TTuple<EMovieSceneRootMotionDestination, FString>& Destination : Destinations)
	{
		TArray<FTransform> TaskPose;
		TArray<FTransform> NodePose;

		bool bAnyBoneMoved = false;
		if (!PoseForBackend(Destination.Get<0>(), false, TaskPose, &bAnyBoneMoved)
			|| !PoseForBackend(Destination.Get<0>(), true, NodePose))
		{
			AddError(FString::Printf(
				TEXT("The %s fixture could not be built."), *Destination.Get<1>()));
			return false;
		}

		if (TaskPose.Num() == 0 || TaskPose.Num() != NodePose.Num())
		{
			AddError(FString::Printf(
				TEXT("The %s destination read back %d bones against %d."),
				*Destination.Get<1>(), TaskPose.Num(), NodePose.Num()));
			return false;
		}

		bool bBackendsAgree = true;
		for (int32 Bone = 0; Bone < TaskPose.Num(); ++Bone)
		{
			if (!TaskPose[Bone].GetTranslation().Equals(NodePose[Bone].GetTranslation(), GPositionTolerance))
			{
				bBackendsAgree = false;
				AddError(FString::Printf(
					TEXT("The %s destination: bone %d is at %s on the task backend against %s on the AnimOp backend."),
					*Destination.Get<1>(), Bone,
					*TaskPose[Bone].GetTranslation().ToString(),
					*NodePose[Bone].GetTranslation().ToString()));
				break;
			}
		}

		TestTrue(
			*FString::Printf(TEXT("The %s destination poses the mesh at all"), *Destination.Get<1>()),
			bAnyBoneMoved);

		TestTrue(
			*FString::Printf(TEXT("Both backends agree on the %s destination"), *Destination.Get<1>()),
			bBackendsAgree);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerSequenceParity_RootMotionToActor,
	"MovieScene.AnimMixer.SequenceParity.RootMotionToActor",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerSequenceParity_RootMotionToActor::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	FScopedAnimOpCVar RestoreCVar;

	FMixerSequenceFixture Fixture;
	if (!Fixture.Setup())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	// A destination outside the pose is the case a bake cannot reach, because bake skips the store
	// step and captures the root motion attribute instead. Nothing else covers root motion actually
	// arriving on the actor, which is all a user ever sees of it.
	const bool bBuilt =
		Fixture.AddAnimationLayer(MakeTestAnimSequence(Fixture.GetSkeleton(), 2.0f, 0), 0, 1.0f) != nullptr
		&& Fixture.AddRootMotionSection(EMovieSceneRootMotionDestination::Actor) != nullptr;

	if (!bBuilt || !Fixture.StartPlayer())
	{
		AddError(TEXT("The root motion fixture could not be built."));
		return false;
	}

	constexpr int32 MovedFrame = 20;

	const FTransform TaskStart = Fixture.EvaluateAndReadActorTransform(false, 0);
	const FTransform TaskMoved = Fixture.EvaluateAndReadActorTransform(false, MovedFrame);
	const FTransform NodeStart = Fixture.EvaluateAndReadActorTransform(true, 0);
	const FTransform NodeMoved = Fixture.EvaluateAndReadActorTransform(true, MovedFrame);

	// An actor that stayed where it was would compare equal against the other backend and report
	// parity, which is how a store step that does nothing at all goes unnoticed.
	constexpr double MinimumTravel = 1.0;

	TestTrue(
		TEXT("The task backend moved the actor"),
		(TaskMoved.GetTranslation() - TaskStart.GetTranslation()).Size() > MinimumTravel);
	TestTrue(
		TEXT("The AnimOp backend moved the actor"),
		(NodeMoved.GetTranslation() - NodeStart.GetTranslation()).Size() > MinimumTravel);

	if (!TaskMoved.GetTranslation().Equals(NodeMoved.GetTranslation(), GPositionTolerance))
	{
		AddError(FString::Printf(
			TEXT("The actor landed at %s on the task backend against %s on the AnimOp backend."),
			*TaskMoved.GetTranslation().ToString(),
			*NodeMoved.GetTranslation().ToString()));
	}

	const double RotationError = 1.0 - FMath::Abs(TaskMoved.GetRotation() | NodeMoved.GetRotation());
	if (RotationError > GRotationTolerance)
	{
		AddError(FString::Printf(
			TEXT("The actor faced %s on the task backend against %s on the AnimOp backend."),
			*TaskMoved.GetRotation().ToString(),
			*NodeMoved.GetRotation().ToString()));
	}

	Fixture.Teardown();
	return true;
}

/**
 * Root motion to the actor with an upper body layer masked over the pose that carries it, comparing the
 * two backends. The layer's animation carries a curve the skeleton does not declare, exercising the masked
 * blend's handling of a value that only one side has.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerSequenceParity_MaskedLayerRootMotionToActor,
	"MovieScene.AnimMixer.SequenceParity.MaskedLayerRootMotionToActor",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerSequenceParity_MaskedLayerRootMotionToActor::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	UObject* BlendMask = LoadObject<UObject>(nullptr, GUpperBodyMaskPath);
	if (!BlendMask || !LoadObject<USkeletalMesh>(nullptr, GMaskedMeshPath))
	{
		AddError(TEXT("The mannequin mesh and blend mask this test compares could not be loaded."));
		return false;
	}

	FScopedAnimOpCVar RestoreCVar;

	FMixerSequenceFixture Fixture;
	if (!Fixture.Setup(GMaskedMeshPath))
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	USkeleton* Skeleton = Fixture.GetSkeleton();
	const bool bBuilt =
		Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 0), 0, 1.0f) != nullptr
		&& Fixture.AddAnimationLayer(
			MakeTestAnimSequence(Skeleton, 2.0f, 1, false, true, TEXT("MixerParityLayerOnlyCurve")), 1, 1.0f) != nullptr
		&& AddMaskToLayer(Fixture, 1, BlendMask)
		&& Fixture.AddRootMotionSection(EMovieSceneRootMotionDestination::Actor) != nullptr;

	if (!bBuilt || !Fixture.StartPlayer())
	{
		AddError(TEXT("The masked root motion fixture could not be built."));
		return false;
	}

	constexpr int32 MovedFrame = 20;

	const FTransform TaskStart = Fixture.EvaluateAndReadActorTransform(false, 0);
	const FTransform TaskMoved = Fixture.EvaluateAndReadActorTransform(false, MovedFrame);
	const FTransform NodeStart = Fixture.EvaluateAndReadActorTransform(true, 0);
	const FTransform NodeMoved = Fixture.EvaluateAndReadActorTransform(true, MovedFrame);

	constexpr double MinimumTravel = 1.0;

	TestTrue(
		TEXT("The task backend moved the actor under the mask"),
		(TaskMoved.GetTranslation() - TaskStart.GetTranslation()).Size() > MinimumTravel);
	TestTrue(
		TEXT("The AnimOp backend moved the actor under the mask"),
		(NodeMoved.GetTranslation() - NodeStart.GetTranslation()).Size() > MinimumTravel);

	if (!TaskMoved.GetTranslation().Equals(NodeMoved.GetTranslation(), GPositionTolerance))
	{
		AddError(FString::Printf(
			TEXT("Under the mask the actor landed at %s on the task backend against %s on the AnimOp backend."),
			*TaskMoved.GetTranslation().ToString(),
			*NodeMoved.GetTranslation().ToString()));
	}

	const double RotationError = 1.0 - FMath::Abs(TaskMoved.GetRotation() | NodeMoved.GetRotation());
	if (RotationError > GRotationTolerance)
	{
		AddError(FString::Printf(
			TEXT("Under the mask the actor faced %s on the task backend against %s on the AnimOp backend."),
			*TaskMoved.GetRotation().ToString(),
			*NodeMoved.GetRotation().ToString()));
	}

	Fixture.Teardown();
	return true;
}

/**
 * Root motion to the actor with the section's offset settings and a keyed transform track.
 *
 * Both only enter through the conversion to world space, so an actor that ignored them would still
 * travel and would still agree with the other backend if that ignored them too. The same content is
 * evaluated without them as well, and each backend has to land somewhere else once they are added.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerSequenceParity_RootMotionOffsetsToActor,
	"MovieScene.AnimMixer.SequenceParity.RootMotionOffsetsToActor",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerSequenceParity_RootMotionOffsetsToActor::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	FScopedAnimOpCVar RestoreCVar;

	constexpr int32 MovedFrame = 20;

	struct FLandingPoints
	{
		FTransform Task;
		FTransform Node;
		bool bBuilt = false;
	};

	auto Evaluate = [this](bool bWithOffsets) -> FLandingPoints
	{
		FLandingPoints Result;

		FMixerSequenceFixture Fixture;
		if (!Fixture.Setup())
		{
			AddError(Fixture.FailureReason);
			return Result;
		}

		UMovieSceneSkeletalAnimationSection* Section =
			Fixture.AddAnimationLayer(MakeTestAnimSequence(Fixture.GetSkeleton(), 2.0f, 0), 0, 1.0f);
		if (!Section || Fixture.AddRootMotionSection(EMovieSceneRootMotionDestination::Actor) == nullptr)
		{
			AddError(TEXT("The root motion fixture could not be built."));
			return Result;
		}

		if (bWithOffsets)
		{
			UMovieSceneRootMotionSettingsDecoration* Settings =
				Section->GetOrCreateDecoration<UMovieSceneRootMotionSettingsDecoration>();
			UMovieScene3DTransformTrack* TransformTrack =
				Fixture.MovieScene->AddTrack<UMovieScene3DTransformTrack>(Fixture.Binding);
			if (!Settings || !TransformTrack)
			{
				AddError(TEXT("The offset settings or the transform track could not be added."));
				return Result;
			}

			Settings->TransformMode.SetDefault(static_cast<uint8>(EMovieSceneRootMotionTransformMode::Offset));
			Settings->Location[0].SetDefault(150.0);
			Settings->Rotation[2].SetDefault(90.0);

			UMovieScene3DTransformSection* TransformSection =
				Cast<UMovieScene3DTransformSection>(TransformTrack->CreateNewSection());
			if (TransformSection == nullptr)
			{
				AddError(TEXT("The transform section could not be created."));
				return Result;
			}
			TransformSection->SetRange(TRange<FFrameNumber>::All());
			TransformTrack->AddSection(*TransformSection);

			// Location first, then rotation, as the section lays out its channels.
			TArrayView<FMovieSceneDoubleChannel*> Channels =
				TransformSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
			if (Channels.Num() < 6)
			{
				AddError(TEXT("The transform section has no location and rotation channels."));
				return Result;
			}
			Channels[0]->SetDefault(400.0);
			Channels[1]->SetDefault(-250.0);
			Channels[5]->SetDefault(45.0);
		}

		if (!Fixture.StartPlayer())
		{
			AddError(TEXT("The sequence player could not be started."));
			return Result;
		}

		Fixture.EvaluateAndReadActorTransform(false, 0);
		Result.Task = Fixture.EvaluateAndReadActorTransform(false, MovedFrame);
		Fixture.EvaluateAndReadActorTransform(true, 0);
		Result.Node = Fixture.EvaluateAndReadActorTransform(true, MovedFrame);
		Result.bBuilt = true;

		Fixture.Teardown();
		return Result;
	};

	const FLandingPoints Plain = Evaluate(false);
	const FLandingPoints Offset = Evaluate(true);
	if (!Plain.bBuilt || !Offset.bBuilt)
	{
		return false;
	}

	constexpr double MinimumShift = 1.0;

	TestTrue(
		TEXT("The offsets and transform track moved the actor on the task backend"),
		(Offset.Task.GetTranslation() - Plain.Task.GetTranslation()).Size() > MinimumShift);
	TestTrue(
		TEXT("The offsets and transform track moved the actor on the AnimOp backend"),
		(Offset.Node.GetTranslation() - Plain.Node.GetTranslation()).Size() > MinimumShift);

	if (!Offset.Task.GetTranslation().Equals(Offset.Node.GetTranslation(), GPositionTolerance))
	{
		AddError(FString::Printf(
			TEXT("With offsets the actor landed at %s on the task backend against %s on the AnimOp backend."),
			*Offset.Task.GetTranslation().ToString(),
			*Offset.Node.GetTranslation().ToString()));
	}

	const double RotationError = 1.0 - FMath::Abs(Offset.Task.GetRotation() | Offset.Node.GetRotation());
	if (RotationError > GRotationTolerance)
	{
		AddError(FString::Printf(
			TEXT("With offsets the actor faced %s on the task backend against %s on the AnimOp backend."),
			*Offset.Task.GetRotation().ToString(),
			*Offset.Node.GetRotation().ToString()));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerSequenceParity_SameLayerAverage,
	"MovieScene.AnimMixer.SequenceParity.SameLayerAverage",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerSequenceParity_SameLayerAverage::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	FScopedAnimOpCVar RestoreCVar;

	FMixerSequenceFixture Fixture;
	if (!Fixture.Setup())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	// Two sections overlapping on one layer are averaged rather than blended, which is the only case
	// that reaches the overwrite and accumulate ops. Both carry root motion, so it also covers
	// weighting the root through an average rather than through a two way blend.
	USkeleton* Skeleton = Fixture.GetSkeleton();
	const bool bAdded =
		Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 0), 0, 0.75f) != nullptr
		&& Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 1), 0, 0.25f) != nullptr;

	if (!bAdded || !Fixture.StartPlayer())
	{
		AddError(TEXT("The same layer fixture could not be built."));
		return false;
	}

	constexpr int32 NumSamples = 6;
	const TArray<AnimMixerBakeEvaluation::FBakeResult> TaskRun = Fixture.Bake(false, NumSamples);
	const TArray<AnimMixerBakeEvaluation::FBakeResult> NodeRun = Fixture.Bake(true, NumSamples);

	CompareBakedRuns(*this, TaskRun, NodeRun, TEXT("SameLayerAverage"));

	Fixture.Teardown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerSequenceParity_Mirrored,
	"MovieScene.AnimMixer.SequenceParity.Mirrored",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerSequenceParity_Mirrored::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	FScopedAnimOpCVar RestoreCVar;

	FMixerSequenceFixture Fixture;
	if (!Fixture.Setup())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	// Mirroring is its own op on the anim node side, replacing a mirroring evaluation task. One
	// mirrored layer over an unmirrored one also puts the mirrored pose through a blend, so a
	// mirroring op that ran at the wrong point in the chain would show up here too.
	USkeleton* Skeleton = Fixture.GetSkeleton();
	UMirrorDataTable* MirrorTable = MakeTestMirrorTable(Skeleton);

	UMovieSceneSkeletalAnimationSection* Base =
		Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 0), 0, 1.0f);
	UMovieSceneSkeletalAnimationSection* Mirrored =
		Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 1), 1, 0.75f);

	if (!Base || !Mirrored)
	{
		AddError(TEXT("The animation sections could not be added to the mixer track."));
		return false;
	}

	Fixture.MirrorSection(Mirrored, MirrorTable);

	if (!Fixture.StartPlayer())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	constexpr int32 NumSamples = 6;
	const TArray<AnimMixerBakeEvaluation::FBakeResult> TaskRun = Fixture.Bake(false, NumSamples);
	const TArray<AnimMixerBakeEvaluation::FBakeResult> NodeRun = Fixture.Bake(true, NumSamples);

	CompareBakedRuns(*this, TaskRun, NodeRun, TEXT("Mirrored"));

	Fixture.Teardown();

	// Comparing the backends says they agree, not that either mirrored anything. The same
	// arrangement without the decoration has to come out different, or a mirror table that quietly
	// did nothing would satisfy the comparison above.
	FMixerSequenceFixture Unmirrored;
	if (!Unmirrored.Setup())
	{
		AddError(Unmirrored.FailureReason);
		return false;
	}

	USkeleton* PlainSkeleton = Unmirrored.GetSkeleton();
	const bool bBuilt =
		Unmirrored.AddAnimationLayer(MakeTestAnimSequence(PlainSkeleton, 2.0f, 0), 0, 1.0f) != nullptr
		&& Unmirrored.AddAnimationLayer(MakeTestAnimSequence(PlainSkeleton, 2.0f, 1), 1, 0.75f) != nullptr;

	if (!bBuilt || !Unmirrored.StartPlayer())
	{
		AddError(TEXT("The unmirrored comparison fixture could not be built."));
		return false;
	}

	const TArray<AnimMixerBakeEvaluation::FBakeResult> PlainRun = Unmirrored.Bake(false, 1);

	TestTrue(TEXT("Mirroring actually changed the pose"),
		MeasureFirstFrameDelta(TaskRun, PlainRun) > GPositionTolerance);

	Unmirrored.Teardown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerSequenceParity_Crossfade,
	"MovieScene.AnimMixer.SequenceParity.Crossfade",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerSequenceParity_Crossfade::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	FScopedAnimOpCVar RestoreCVar;

	FMixerSequenceFixture Fixture;
	if (!Fixture.Setup())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	// A crossfade is the one arrangement that still lowers to a two-input node, because both of its
	// sides are its own children rather than something an earlier contribution left on the stack.
	USkeleton* Skeleton = Fixture.GetSkeleton();

	constexpr int32 TicksPerSecond = FMixerSequenceFixture::TickResolution;

	// Overlapping early, so the baked frames land inside the crossfade rather than before it, and
	// with each section extending past the overlap so the mixer treats it as a transition.
	UMovieSceneSkeletalAnimationSection* From =
		Fixture.AddAnimationSpan(MakeTestAnimSequence(Skeleton, 2.0f, 0), 0, 1.0f, 0, TicksPerSecond);
	UMovieSceneSkeletalAnimationSection* To =
		Fixture.AddAnimationSpan(MakeTestAnimSequence(Skeleton, 2.0f, 1), 0, 1.0f, TicksPerSecond / 10, TicksPerSecond * 2);

	if (!From || !To)
	{
		AddError(TEXT("The animation sections could not be added to the mixer track."));
		return false;
	}

	UMovieSceneAnimCrossfadeTransitionSection* Transition =
		Fixture.AddTransition<UMovieSceneAnimCrossfadeTransitionSection>(From, To);
	if (!Transition || !Transition->IsValid())
	{
		AddError(TEXT("The crossfade transition was not accepted as valid."));
		return false;
	}

	if (!Fixture.StartPlayer())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	constexpr int32 NumSamples = 12;
	const TArray<AnimMixerBakeEvaluation::FBakeResult> TaskRun = Fixture.Bake(false, NumSamples);
	const TArray<AnimMixerBakeEvaluation::FBakeResult> NodeRun = Fixture.Bake(true, NumSamples);

	CompareBakedRuns(*this, TaskRun, NodeRun, TEXT("Crossfade"));

	// Agreement between the backends does not say either of them blended anything. Pinning the curve
	// to each end has to produce different poses, or a transition whose weight went nowhere would
	// satisfy the comparison above.
	Transition->BlendCurve.Reset();
	Transition->BlendCurve.SetDefault(0.0f);
	const TArray<AnimMixerBakeEvaluation::FBakeResult> FromEndRun = Fixture.Bake(true, NumSamples);

	Transition->BlendCurve.Reset();
	Transition->BlendCurve.SetDefault(1.0f);
	const TArray<AnimMixerBakeEvaluation::FBakeResult> ToEndRun = Fixture.Bake(true, NumSamples);

	const double CrossfadeDelta = MeasureLargestDelta(FromEndRun, ToEndRun);
	TestTrue(
		FString::Printf(TEXT("The transition's weight reaches the blend (largest difference %.4f)"), CrossfadeDelta),
		CrossfadeDelta > GPositionTolerance);

	Fixture.Teardown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerSequenceParity_DeadBlendTransition,
	"MovieScene.AnimMixer.SequenceParity.DeadBlendTransition",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerSequenceParity_DeadBlendTransition::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	FScopedAnimOpCVar RestoreCVar;

	FMixerSequenceFixture Fixture;
	if (!Fixture.Setup())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	// A dead blend stops evaluating the outgoing side after the first two frames and extrapolates it
	// from snapshots instead. The two backends reach that through different extrapolation maths - the
	// section states half-lives, the operation derives its decay time from thresholds - so this checks
	// the blend behaves rather than that the two agree bone for bone.
	USkeleton* Skeleton = Fixture.GetSkeleton();

	constexpr int32 TicksPerSecond = FMixerSequenceFixture::TickResolution;

	UMovieSceneSkeletalAnimationSection* From =
		Fixture.AddAnimationSpan(MakeTestAnimSequence(Skeleton, 2.0f, 0), 0, 1.0f, 0, TicksPerSecond);
	UMovieSceneSkeletalAnimationSection* To =
		Fixture.AddAnimationSpan(MakeTestAnimSequence(Skeleton, 2.0f, 1), 0, 1.0f, TicksPerSecond / 10, TicksPerSecond * 2);

	if (!From || !To)
	{
		AddError(TEXT("The animation sections could not be added to the mixer track."));
		return false;
	}

	UMovieSceneAnimCrossfadeTransitionSection* Crossfade =
		Fixture.AddTransition<UMovieSceneAnimCrossfadeTransitionSection>(From, To);
	if (!Crossfade)
	{
		AddError(TEXT("The row produced no transition for the overlapping sections."));
		return false;
	}

	// Changing a transition's type replaces the section, the same way the context menu does.
	UMovieSceneAnimTransitionSectionBase* Transition =
		Fixture.ChangeTransitionType(Crossfade, UMovieSceneAnimInertialDeadBlendTransitionSection::StaticClass());

	if (!Cast<UMovieSceneAnimInertialDeadBlendTransitionSection>(Transition) || !Transition->IsValid())
	{
		AddError(TEXT("The transition could not be changed to an inertial dead blend."));
		return false;
	}

	if (!Fixture.StartPlayer())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	constexpr int32 NumSamples = 20;
	const TArray<AnimMixerBakeEvaluation::FBakeResult> NodeRun = Fixture.Bake(true, NumSamples);

	if (NodeRun.Num() != NumSamples)
	{
		AddError(FString::Printf(TEXT("Baked %d frames of %d."), NodeRun.Num(), NumSamples));
		return false;
	}

	// Every frame has to produce a usable pose. A dead blend that failed to capture its snapshots
	// contributes nothing, which shows up as a missing pose rather than as a wrong one.
	bool bAllPosesValid = true;
	bool bAllFinite = true;
	for (const AnimMixerBakeEvaluation::FBakeResult& Frame : NodeRun)
	{
		bAllPosesValid &= Frame.Pose.IsValid();
		if (!Frame.Pose.IsValid())
		{
			continue;
		}

		TArray<FTransform> Transforms;
		Transforms.SetNum(Frame.Pose.LocalTransformsView.Num());
		Frame.Pose.CopyTransformsTo(Transforms);
		for (const FTransform& Bone : Transforms)
		{
			bAllFinite &= !Bone.GetTranslation().ContainsNaN() && Bone.GetRotation().IsNormalized();
		}
	}

	TestTrue(TEXT("Every frame of the dead blend produced a pose"), bAllPosesValid);
	TestTrue(TEXT("The extrapolated poses stayed finite and normalized"), bAllFinite);

	// The same arrangement left as a crossfade. Every assertion above also holds for a node that
	// ignored the outgoing side and played the incoming section, so the run has to differ from a
	// transition that blends the two conventionally.
	TArray<AnimMixerBakeEvaluation::FBakeResult> CrossfadeRun;
	{
		FMixerSequenceFixture Reference;
		if (!Reference.Setup())
		{
			AddError(Reference.FailureReason);
			return false;
		}

		USkeleton* ReferenceSkeleton = Reference.GetSkeleton();
		UMovieSceneSkeletalAnimationSection* ReferenceFrom =
			Reference.AddAnimationSpan(MakeTestAnimSequence(ReferenceSkeleton, 2.0f, 0), 0, 1.0f, 0, TicksPerSecond);
		UMovieSceneSkeletalAnimationSection* ReferenceTo =
			Reference.AddAnimationSpan(MakeTestAnimSequence(ReferenceSkeleton, 2.0f, 1), 0, 1.0f, TicksPerSecond / 10, TicksPerSecond * 2);

		if (!ReferenceFrom || !ReferenceTo
			|| !Reference.AddTransition<UMovieSceneAnimCrossfadeTransitionSection>(ReferenceFrom, ReferenceTo)
			|| !Reference.StartPlayer())
		{
			AddError(TEXT("The crossfade comparison fixture could not be built."));
			return false;
		}

		CrossfadeRun = Reference.Bake(true, NumSamples);
		Reference.Teardown();
	}

	TestTrue(
		TEXT("The dead blend differs from a crossfade over the same sections"),
		MeasureLargestDelta(NodeRun, CrossfadeRun) > GPositionTolerance);

	// The point of a dead blend is that it moves: extrapolating the outgoing side and settling onto
	// the incoming one. A node that never blended would hold one pose for the whole run.
	const double MovementAcrossBlend = MeasureLargestDelta(
		TArray<AnimMixerBakeEvaluation::FBakeResult>({ NodeRun[0] }),
		TArray<AnimMixerBakeEvaluation::FBakeResult>({ NodeRun.Last() }));

	TestTrue(
		FString::Printf(TEXT("The dead blend moved the pose over its span (largest difference %.4f)"), MovementAcrossBlend),
		MovementAcrossBlend > GPositionTolerance);

	Fixture.Teardown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerSequenceParity_Bus,
	"MovieScene.AnimMixer.SequenceParity.Bus",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerSequenceParity_Bus::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	FScopedAnimOpCVar RestoreCVar;

	FMixerSequenceFixture Fixture;
	if (!Fixture.Setup())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	// One mixer writes a bus and another reads it, which is the case where a mixer's result becomes
	// another mixer's input rather than going to the mesh.
	USkeleton* Skeleton = Fixture.GetSkeleton();
	static const FName BusName(TEXT("ParityTestBus"));

	const bool bBuilt =
		Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 0), 0, 1.0f) != nullptr
		&& Fixture.AddBusWriterTrack(BusName, MakeTestAnimSequence(Skeleton, 2.0f, 2)) != nullptr
		&& Fixture.AddBusReaderSection(BusName, 1, 0.25f) != nullptr;

	if (!bBuilt || !Fixture.StartPlayer())
	{
		AddError(TEXT("The bus fixture could not be built."));
		return false;
	}

	constexpr int32 NumSamples = 6;
	const TArray<AnimMixerBakeEvaluation::FBakeResult> TaskRun = Fixture.Bake(false, NumSamples);
	const TArray<AnimMixerBakeEvaluation::FBakeResult> NodeRun = Fixture.Bake(true, NumSamples);

	CompareBakedRuns(*this, TaskRun, NodeRun, TEXT("Bus"));

	Fixture.Teardown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerSequenceParity_BusWeightSweep,
	"MovieScene.AnimMixer.SequenceParity.BusWeightSweep",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerSequenceParity_BusWeightSweep::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	FScopedAnimOpCVar RestoreCVar;

	// Reading the root motion each backend produces as the reader weight changes says whether the
	// bus pose is being weighted at all, weighted twice, or weighted the wrong way round.
	static const FName BusName(TEXT("ParityTestBus"));
	const float Weights[] = { 0.0f, 0.25f, 0.5f, 1.0f };

	for (const float Weight : Weights)
	{
		FMixerSequenceFixture Fixture;
		if (!Fixture.Setup())
		{
			AddError(Fixture.FailureReason);
			return false;
		}

		USkeleton* Skeleton = Fixture.GetSkeleton();
		const bool bBuilt =
			Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 0), 0, 1.0f) != nullptr
			&& Fixture.AddBusWriterTrack(BusName, MakeTestAnimSequence(Skeleton, 2.0f, 2)) != nullptr
			&& Fixture.AddBusReaderSection(BusName, 1, Weight) != nullptr;

		if (!bBuilt || !Fixture.StartPlayer())
		{
			AddError(TEXT("The bus fixture could not be built."));
			return false;
		}

		const TArray<AnimMixerBakeEvaluation::FBakeResult> TaskRun = Fixture.Bake(false, 1);
		const TArray<AnimMixerBakeEvaluation::FBakeResult> NodeRun = Fixture.Bake(true, 1);

		if (TaskRun.Num() == 0 || NodeRun.Num() == 0)
		{
			AddError(FString::Printf(TEXT("bus weight %.2f produced no comparable pose."), Weight));
			return false;
		}

		const FVector TaskRoot = TaskRun[0].RootMotionTransform.GetTranslation();
		const FVector NodeRoot = NodeRun[0].RootMotionTransform.GetTranslation();

		TestTrue(
			*FString::Printf(TEXT("Both backends agree on the root at bus weight %.2f: %s against %s"),
				Weight, *TaskRoot.ToString(), *NodeRoot.ToString()),
			TaskRoot.Equals(NodeRoot, GPositionTolerance));

		CompareBakedRuns(*this, TaskRun, NodeRun,
			*FString::Printf(TEXT("bus weight %.2f"), Weight));

		Fixture.Teardown();
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerSequenceParity_WeightSweep,
	"MovieScene.AnimMixer.SequenceParity.WeightSweep",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerSequenceParity_WeightSweep::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	FScopedAnimOpCVar RestoreCVar;

	// Reading the disagreement as a function of weight says which operation is wrong. A constant
	// offset, a difference that grows with weight, and one that vanishes at a half and at one are
	// each produced by a different mistake.
	const float Weights[] = { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };

	for (const float Weight : Weights)
	{
		FMixerSequenceFixture Fixture;
		if (!Fixture.Setup())
		{
			AddError(Fixture.FailureReason);
			return false;
		}

		USkeleton* Skeleton = Fixture.GetSkeleton();
		const bool bAdded =
			Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 0), 0, 1.0f) != nullptr
			&& Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 1), 1, Weight) != nullptr;

		if (!bAdded || !Fixture.StartPlayer())
		{
			AddError(TEXT("The two layer fixture could not be built."));
			return false;
		}

		const TArray<AnimMixerBakeEvaluation::FBakeResult> TaskRun = Fixture.Bake(false, 1);
		const TArray<AnimMixerBakeEvaluation::FBakeResult> NodeRun = Fixture.Bake(true, 1);

		const double Delta = MeasureFirstFrameDelta(TaskRun, NodeRun);
		AddInfo(FString::Printf(TEXT("weight %.2f: worst translation delta %.6f"), Weight, Delta));

		if (Delta < 0.0)
		{
			AddError(FString::Printf(TEXT("weight %.2f produced no comparable pose."), Weight));
		}
		else
		{
			TestTrue(
				FString::Printf(TEXT("The backends agree at weight %.2f (off by %.6f)"), Weight, Delta),
				Delta < GPositionTolerance);
		}

		Fixture.Teardown();
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerSequenceParity_TwoLayers,
	"MovieScene.AnimMixer.SequenceParity.TwoLayers",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerSequenceParity_TwoLayers::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	FScopedAnimOpCVar RestoreCVar;

	FMixerSequenceFixture Fixture;
	if (!Fixture.Setup())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	// One layer over another is the smallest case that exercises the inter layer blend, and it
	// separates a blend that is wrong on its own from one that only goes wrong once it accumulates.
	// The weight is deliberately not a half, because at a half a blend reads the same with its two
	// inputs the wrong way round and would hide exactly the kind of mistake this is looking for.
	USkeleton* Skeleton = Fixture.GetSkeleton();
	const bool bAdded =
		Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 0), 0, 1.0f) != nullptr
		&& Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 1), 1, 0.25f) != nullptr;

	if (!bAdded)
	{
		AddError(TEXT("The animation sections could not be added to the mixer track."));
		return false;
	}

	if (!Fixture.StartPlayer())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	constexpr int32 NumSamples = 10;
	const TArray<AnimMixerBakeEvaluation::FBakeResult> TaskRun = Fixture.Bake(false, NumSamples);
	const TArray<AnimMixerBakeEvaluation::FBakeResult> NodeRun = Fixture.Bake(true, NumSamples);

	CompareBakedRuns(*this, TaskRun, NodeRun, TEXT("TwoLayers"));

	Fixture.Teardown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerSequenceParity_LayeredSections,
	"MovieScene.AnimMixer.SequenceParity.LayeredSections",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerSequenceParity_LayeredSections::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	FScopedAnimOpCVar RestoreCVar;

	FMixerSequenceFixture Fixture;
	if (!Fixture.Setup())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	// Three overlapping layers at partial weights, which is what drives the weighted average, the
	// inter layer blend and the renormalisation that follows them.
	USkeleton* Skeleton = Fixture.GetSkeleton();
	const bool bAdded =
		Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 0), 0, 1.0f) != nullptr
		&& Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 1), 1, 0.5f) != nullptr
		&& Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 2), 2, 0.25f) != nullptr;

	if (!bAdded)
	{
		AddError(TEXT("The animation sections could not be added to the mixer track."));
		return false;
	}

	if (!Fixture.StartPlayer())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	constexpr int32 NumSamples = 10;
	const TArray<AnimMixerBakeEvaluation::FBakeResult> TaskRun = Fixture.Bake(false, NumSamples);
	const TArray<AnimMixerBakeEvaluation::FBakeResult> NodeRun = Fixture.Bake(true, NumSamples);

	CompareBakedRuns(*this, TaskRun, NodeRun, TEXT("LayeredSections"));

	Fixture.Teardown();
	return true;
}

namespace UE::MovieScene::Tests
{

/** Whether a baked run actually animates, rather than holding one pose for its whole length. */
static bool RunHasMotion(const TArray<AnimMixerBakeEvaluation::FBakeResult>& Run)
{
	if (Run.Num() < 2 || !Run[0].Pose.IsValid())
	{
		return false;
	}

	TArray<FTransform> First;
	First.SetNum(Run[0].Pose.LocalTransformsView.Num());
	Run[0].Pose.CopyTransformsTo(First);

	for (int32 Frame = 1; Frame < Run.Num(); ++Frame)
	{
		if (!Run[Frame].Pose.IsValid() || Run[Frame].Pose.LocalTransformsView.Num() != First.Num())
		{
			continue;
		}

		TArray<FTransform> Later;
		Later.SetNum(Run[Frame].Pose.LocalTransformsView.Num());
		Run[Frame].Pose.CopyTransformsTo(Later);

		for (int32 Bone = 0; Bone < First.Num(); ++Bone)
		{
			if (!First[Bone].GetTranslation().Equals(Later[Bone].GetTranslation(), 0.01))
			{
				return true;
			}
		}
	}

	return false;
}

/** Writes a run's first frame out, so a disagreement between backends can be read directly. */
static void LogFirstFrame(FAutomationTestBase& Test, const TArray<AnimMixerBakeEvaluation::FBakeResult>& Run, const TCHAR* Label)
{
	if (Run.Num() == 0 || !Run[0].Pose.IsValid())
	{
		Test.AddInfo(FString::Printf(TEXT("%s: no valid pose."), Label));
		return;
	}

	TArray<FTransform> Transforms;
	Transforms.SetNum(Run[0].Pose.LocalTransformsView.Num());
	Run[0].Pose.CopyTransformsTo(Transforms);

	const int32 NumToLog = FMath::Min(3, Transforms.Num());
	for (int32 Bone = 0; Bone < NumToLog; ++Bone)
	{
		Test.AddInfo(FString::Printf(TEXT("%s bone %d: T=%s R=%s"),
			Label, Bone,
			*Transforms[Bone].GetTranslation().ToString(),
			*Transforms[Bone].GetRotation().ToString()));
	}

	Test.AddInfo(FString::Printf(TEXT("%s: %d bones, %d curves, root=%s"),
		Label, Run[0].Pose.GetNumBones(), Run[0].Curves.Num(), *Run[0].RootMotionTransform.ToString()));
}

} // namespace UE::MovieScene::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerSequenceParity_BothBackendsAnimate,
	"MovieScene.AnimMixer.SequenceParity.BothBackendsAnimate",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerSequenceParity_BothBackendsAnimate::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	FScopedAnimOpCVar RestoreCVar;

	FMixerSequenceFixture Fixture;
	if (!Fixture.Setup())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	UAnimSequence* Anim = MakeTestAnimSequence(Fixture.GetSkeleton(), 2.0f, 0);
	if (!Fixture.AddAnimationLayer(Anim, 0, 1.0f))
	{
		AddError(TEXT("The animation section could not be added to the mixer track."));
		return false;
	}

	if (!Fixture.StartPlayer())
	{
		AddError(Fixture.FailureReason);
		return false;
	}

	// A backend that quietly emits a static reference pose would satisfy any comparison against
	// itself, so each one is checked for motion on its own before they are compared to each other.
	constexpr int32 NumSamples = 10;
	const TArray<AnimMixerBakeEvaluation::FBakeResult> TaskRun = Fixture.Bake(false, NumSamples);
	const TArray<AnimMixerBakeEvaluation::FBakeResult> NodeRun = Fixture.Bake(true, NumSamples);

	LogFirstFrame(*this, TaskRun, TEXT("task"));
	LogFirstFrame(*this, NodeRun, TEXT("node"));

	TestTrue(TEXT("The evaluation task backend animated the pose"), RunHasMotion(TaskRun));
	TestTrue(TEXT("The anim node backend animated the pose"), RunHasMotion(NodeRun));

	Fixture.Teardown();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
