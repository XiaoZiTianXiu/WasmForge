// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/AnimMixerSequenceParityFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "UAFDataRegistry.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "ReferencePose.h"
#include "Systems/MovieSceneRootMotionSystem.h"

namespace UE::MovieScene::Tests
{

/** Gives a section its own root motion settings, which wrap its contribution in root motion ops. */
static void SetSectionRootMotionMode(
	UMovieSceneSkeletalAnimationSection* Section,
	EMovieSceneRootMotionTransformMode Mode)
{
	if (UMovieSceneRootMotionSettingsDecoration* Settings =
		Section->GetOrCreateDecoration<UMovieSceneRootMotionSettingsDecoration>())
	{
		Settings->TransformMode.SetDefault(static_cast<uint8>(Mode));
	}
}

} // namespace UE::MovieScene::Tests

/**
 * Arrangements that change shape between one evaluation and the next.
 *
 * A live anim node holds a reference to the description it was built from, so a description that is
 * freed while its node survives leaves the node reading released memory the next time it updates.
 * The parity tests all build an arrangement once and then evaluate it, which never exercises that.
 * These change the arrangement with nodes already built, the way editing a sequence does.
 */

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerNodeLifetime_TransitionAddedAfterEvaluating,
	"MovieScene.AnimMixer.NodeLifetime.TransitionAddedAfterEvaluating",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerNodeLifetime_TransitionAddedAfterEvaluating::RunTest(const FString&)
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

	USkeleton* Skeleton = Fixture.GetSkeleton();
	constexpr int32 TicksPerSecond = FMixerSequenceFixture::TickResolution;

	// Overlapping on one row, which is the arrangement a transition is made from, but without one
	// authored yet. This is the sequence as it stands before the sections are dragged together.
	UMovieSceneSkeletalAnimationSection* From =
		Fixture.AddAnimationSpan(MakeTestAnimSequence(Skeleton, 2.0f, 0), 0, 1.0f, 0, TicksPerSecond);
	UMovieSceneSkeletalAnimationSection* To =
		Fixture.AddAnimationSpan(MakeTestAnimSequence(Skeleton, 2.0f, 1), 0, 1.0f, TicksPerSecond / 10, TicksPerSecond * 2);

	if (!From || !To)
	{
		AddError(TEXT("The two overlapping animation sections could not be built."));
		return false;
	}

	// Per-section root motion settings wrap each contribution in root motion operations, so the
	// contributions sit under something other than the container that matches them by section.
	SetSectionRootMotionMode(From, EMovieSceneRootMotionTransformMode::Asset);
	SetSectionRootMotionMode(To, EMovieSceneRootMotionTransformMode::AccumulatedOffset);

	if (Fixture.AddRootMotionSection(EMovieSceneRootMotionDestination::Component) == nullptr
		|| !Fixture.StartPlayer())
	{
		AddError(TEXT("The root motion destination could not be set up."));
		return false;
	}

	// Evaluating first is what makes this a lifetime test rather than another parity one: the node
	// tree exists and its nodes hold references into the published descriptions before the shape
	// changes underneath them.
	const TArray<FTransform> BeforeTransition = Fixture.EvaluateAndReadMeshPose(true, 3);
	if (BeforeTransition.Num() == 0)
	{
		AddError(TEXT("The arrangement produced no pose before the transition was added."));
		return false;
	}

	UMovieSceneAnimCrossfadeTransitionSection* Transition =
		Fixture.AddTransition<UMovieSceneAnimCrossfadeTransitionSection>(From, To);
	if (!Transition || !Transition->IsValid())
	{
		AddError(TEXT("The crossfade transition was not accepted as valid."));
		return false;
	}

	// The two contributions have become one transition over both of them, so the descriptions the
	// existing nodes were built from are no longer in the tree.
	const TArray<FTransform> AfterTransition = Fixture.EvaluateAndReadMeshPose(true, 3);

	TestTrue(
		TEXT("The arrangement still produces a pose once the transition has been added"),
		AfterTransition.Num() == BeforeTransition.Num());

	Fixture.Teardown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerNodeLifetime_SectionAddedAfterEvaluating,
	"MovieScene.AnimMixer.NodeLifetime.SectionAddedAfterEvaluating",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerNodeLifetime_SectionAddedAfterEvaluating::RunTest(const FString&)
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

	USkeleton* Skeleton = Fixture.GetSkeleton();

	if (Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 0), 0, 1.0f) == nullptr
		|| !Fixture.StartPlayer())
	{
		AddError(TEXT("The base animation layer could not be built."));
		return false;
	}

	const TArray<FTransform> OneLayer = Fixture.EvaluateAndReadMeshPose(true, 3);
	if (OneLayer.Num() == 0)
	{
		AddError(TEXT("The single layer produced no pose."));
		return false;
	}

	// A second layer turns the single contribution into a run of two, which is a different tree.
	if (Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 1), 1, 1.0f) == nullptr)
	{
		AddError(TEXT("The second animation layer could not be added."));
		return false;
	}

	const TArray<FTransform> TwoLayers = Fixture.EvaluateAndReadMeshPose(true, 3);

	TestTrue(
		TEXT("The arrangement still produces a pose once a layer has been added"),
		TwoLayers.Num() == OneLayer.Num());

	Fixture.Teardown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerNodeLifetime_SectionRemovedAfterEvaluating,
	"MovieScene.AnimMixer.NodeLifetime.SectionRemovedAfterEvaluating",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerNodeLifetime_SectionRemovedAfterEvaluating::RunTest(const FString&)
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

	USkeleton* Skeleton = Fixture.GetSkeleton();

	UMovieSceneSkeletalAnimationSection* Base =
		Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 0), 0, 1.0f);
	UMovieSceneSkeletalAnimationSection* Layer =
		Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 1), 1, 1.0f);

	if (!Base || !Layer || !Fixture.StartPlayer())
	{
		AddError(TEXT("The two animation layers could not be built."));
		return false;
	}

	const TArray<FTransform> TwoLayers = Fixture.EvaluateAndReadMeshPose(true, 3);
	if (TwoLayers.Num() == 0)
	{
		AddError(TEXT("The two layers produced no pose."));
		return false;
	}

	// Removing the upper contribution leaves its node holding a description the tree no longer has.
	Fixture.MixerTrack->RemoveSection(*Layer);

	const TArray<FTransform> OneLayer = Fixture.EvaluateAndReadMeshPose(true, 3);

	TestTrue(
		TEXT("The arrangement still produces a pose once a layer has been removed"),
		OneLayer.Num() == TwoLayers.Num());

	Fixture.Teardown();
	return true;
}

/**
 * A baked result keeps the reference pose its pose reads through.
 *
 * The data registry hands out a refcounted handle to a mesh's reference pose and drops its own
 * whenever the mesh's required bones change. A baked pose only holds a raw pointer into that
 * memory, so a result that does not own a handle of its own reads a freed reference pose the next
 * time anything asks it how many bones it has.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerBakeLifetime_BakedResultOutlivesReferencePoseEviction,
	"MovieScene.AnimMixer.BakeLifetime.BakedResultOutlivesReferencePoseEviction",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FAnimMixerBakeLifetime_BakedResultOutlivesReferencePoseEviction::RunTest(const FString&)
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

	USkeleton* Skeleton = Fixture.GetSkeleton();

	if (Fixture.AddAnimationLayer(MakeTestAnimSequence(Skeleton, 2.0f, 0), 0, 1.0f) == nullptr
		|| !Fixture.StartPlayer())
	{
		AddError(TEXT("The animation layer could not be built."));
		return false;
	}

	TArray<AnimMixerBakeEvaluation::FBakeResult> Run = Fixture.Bake(true, 4);
	if (Run.Num() == 0 || !Run[0].IsValid())
	{
		AddError(TEXT("The bake produced no valid result to check."));
		return false;
	}

	const UE::UAF::FReferencePose* BakedRefPose = Run[0].Pose.RefPose;
	const int32 NumBonesWhenBaked = Run[0].Pose.GetNumBones();

	TestTrue(
		TEXT("A baked result owns a handle to the reference pose its pose points at"),
		Run[0].RefPoseHandle.IsValid()
			&& &Run[0].RefPoseHandle.GetRef<UE::UAF::FReferencePose>() == BakedRefPose);

	USkeletalMeshComponent* Component = Fixture.Actor->GetSkeletalMeshComponent();
	UE::UAF::FDataRegistry::Get()->RemoveReferencePose(Component);

	// Generating a replacement is what exposes a missing handle: with the baked one released, the
	// allocator is free to hand the same block back out for the new reference pose.
	const UE::UAF::FDataHandle Regenerated =
		UE::UAF::FDataRegistry::Get()->GetOrGenerateReferencePose(Component);

	TestTrue(
		TEXT("A regenerated reference pose does not reuse the block a baked result still reads"),
		&Regenerated.GetRef<UE::UAF::FReferencePose>() != BakedRefPose);

	TestTrue(
		TEXT("A baked pose still reports its bones once the registry has dropped its reference pose"),
		Run[0].Pose.GetLODBoneIndexToSkeletonBoneIndexMap().Num() == NumBonesWhenBaked);

	Fixture.Teardown();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
