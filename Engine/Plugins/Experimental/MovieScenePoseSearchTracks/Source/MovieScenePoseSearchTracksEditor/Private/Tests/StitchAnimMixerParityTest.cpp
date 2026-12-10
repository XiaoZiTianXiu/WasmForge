// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/AnimMixerSequenceParityFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimMixerNodes/MovieSceneLegacyEvalTaskNode.h"
#include "AnimMixerStandaloneEvaluation.h"
#include "Animation/SkeletalMeshActor.h"
#include "UAFDataRegistry.h"
#include "Graph/AnimNext_LODPose.h"
#include "Misc/ScopeExit.h"
#include "ReferencePose.h"
#include "Sections/MovieSceneStitchAnimSection.h"

namespace UE::MovieScene::Tests::Stitch
{

/**
 * A stitch task with its motion match already settled.
 *
 * Choosing the animation is a pose search, needing an indexed database and a pose history that no
 * hand built sequence has. What the anim op backend changed is everything after that choice: the
 * warp towards the target and the sampling of the matched animation. Settling the match by hand is
 * what makes that half reachable without an authored database.
 */
static TSharedPtr<FMovieSceneStitchAnimEvaluationTask> MakeSettledStitchTask(UAnimSequence* MatchedAnimation)
{
	TSharedPtr<FMovieSceneStitchAnimEvaluationTask> Task = MakeShared<FMovieSceneStitchAnimEvaluationTask>();

	Task->StitchData.TargetPoseAsset = MatchedAnimation;
	Task->StitchData.bAuthoritativeRootMotion = true;

	// Somewhere for the warp to aim, far enough that a warped root is obviously not an unwarped one.
	Task->StitchData.TargetTransform = FTransform(FRotator(0.0, 45.0, 0.0), FVector(200.0, 120.0, 0.0));

	Task->InitialTime = 0.0f;
	Task->PreviousTime = 0.25f;
	Task->CurrentTime = 0.5f;
	Task->TimeToTarget = 1.0f;
	Task->InitialRootTransform = FTransform::Identity;
	Task->MeshToActorTransform = FTransform::Identity;

	Task->MatchedAsset = MatchedAnimation;
	Task->MatchedAssetTime = 0.0f;
	Task->MatchedAssetActualIntervalTime = 1.0f;

	return Task;
}

/**
 * A stitch task whose motion match has not settled, which is every stitch on the frame it opens.
 *
 * The search needs a pose history, and a pose history only exists inside a graph update, so the
 * section cannot have resolved one by the time its description is built.
 */
static TSharedPtr<FMovieSceneStitchAnimEvaluationTask> MakeUnsettledStitchTask(UAnimSequence* TargetAnimation)
{
	TSharedPtr<FMovieSceneStitchAnimEvaluationTask> Task = MakeSettledStitchTask(TargetAnimation);

	Task->MatchedAsset = nullptr;
	Task->MatchedAssetTime = 0.0f;
	Task->MatchedAssetActualIntervalTime = 0.0f;

	return Task;
}

/** Runs one description over a reference pose and hands back the bones it produced. */
static bool EvaluateDesc(
	USkeletalMeshComponent* Component,
	TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>&& Desc,
	TArray<FTransform>& OutResult)
{
	using namespace UE::UAF;

	const int32 LODLevel = Component->GetPredictedLODLevel();
	FDataHandle RefPoseHandle = FDataRegistry::Get()->GetOrGenerateReferencePose(Component);
	const FReferencePose& RefPose = RefPoseHandle.GetRef<FReferencePose>();

	constexpr bool bSetRefPose = true;
	constexpr bool bAdditive = false;
	FAnimNextGraphLODPose IncomingPose;
	IncomingPose.LODPose = FLODPoseHeap(RefPose, LODLevel, bSetRefPose, bAdditive);

	TSharedRef<TInstancedStruct<FUAFAnimNodeDesc>> Tree =
		MakeShared<TInstancedStruct<FUAFAnimNodeDesc>>(MoveTemp(Desc));

	FAnimMixerStandaloneEvaluator Evaluator;

	FAnimMixerStandaloneEvaluateArgs Args;
	Args.NodeDesc = Tree;
	Args.MeshComponent = Component;
	Args.DeltaTime = 1.0f / 30.0f;
	Args.IncomingPose = &IncomingPose;

	FAnimNextGraphLODPose Result;
	if (!Evaluator.Evaluate(Args, Result))
	{
		return false;
	}

	OutResult.SetNum(Result.LODPose.LocalTransformsView.Num());
	Result.LODPose.CopyTransformsTo(OutResult);

	return OutResult.Num() > 0;
}

} // namespace UE::MovieScene::Tests::Stitch

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FStitchAnimMixerParity_StitchSection,
	"MovieScene.AnimMixer.SequenceParity.StitchSection",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FStitchAnimMixerParity_StitchSection::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;
	using namespace UE::MovieScene::Tests::Stitch;

	// A mesh and an animation to sample, built the way the sequence tests build theirs.
	FMixerSequenceFixture Fixture;
	if (!Fixture.Setup())
	{
		AddError(Fixture.FailureReason);
		return false;
	}
	ON_SCOPE_EXIT
	{
		Fixture.Teardown();
	};

	USkeletalMeshComponent* Component = Fixture.Actor->GetSkeletalMeshComponent();
	UAnimSequence* MatchedAnimation = MakeTestAnimSequence(Fixture.GetSkeleton(), 2.0f, 1);

	TSharedPtr<FMovieSceneStitchAnimEvaluationTask> Task = MakeSettledStitchTask(MatchedAnimation);

	// The task backend, run through the node that hosts an evaluation task, which is what a consumer
	// of that backend does with it anyway.
	FMovieSceneLegacyEvalTaskDesc TaskDesc;
	TaskDesc.Task = Task;
	TaskDesc.NumInputs = 0;
	TaskDesc.NumOutputs = 1;
	TaskDesc.NumPeekedInputs = 0;

	TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> TaskTree;
	TaskTree.InitializeAs<FMovieSceneLegacyEvalTaskDesc>(MoveTemp(TaskDesc));

	TArray<FTransform> TaskPose;
	if (!EvaluateDesc(Component, MoveTemp(TaskTree), TaskPose))
	{
		AddError(TEXT("The stitch evaluation task produced no pose."));
		return false;
	}

	// The anim op backend, from the description the section publishes every evaluation.
	FAnimMixerNodeDescPtr NodeDesc;
	BuildStitchNodeDesc(Task, NodeDesc);

	if (!NodeDesc.IsValid())
	{
		AddError(TEXT("The stitch section published no node description for a settled match."));
		return false;
	}

	TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> NodeTree = *NodeDesc;

	TArray<FTransform> NodePose;
	if (!EvaluateDesc(Component, MoveTemp(NodeTree), NodePose))
	{
		AddError(TEXT("The stitch node description produced no pose."));
		return false;
	}

	if (TaskPose.Num() == 0 || TaskPose.Num() != NodePose.Num())
	{
		AddError(FString::Printf(
			TEXT("Read back %d bones against %d."), TaskPose.Num(), NodePose.Num()));
		return false;
	}

	// The warp places the root somewhere the animation alone would not, so a root still sitting at
	// the reference pose would mean the sample never reached either backend.
	TestTrue(TEXT("The stitch warped the root away from its reference pose"),
		!TaskPose[0].GetTranslation().IsNearlyZero());

	for (int32 Bone = 0; Bone < TaskPose.Num(); ++Bone)
	{
		if (!TaskPose[Bone].GetTranslation().Equals(NodePose[Bone].GetTranslation(), GPositionTolerance))
		{
			AddError(FString::Printf(
				TEXT("Bone %d through the stitch: translation %s against %s."),
				Bone,
				*TaskPose[Bone].GetTranslation().ToString(),
				*NodePose[Bone].GetTranslation().ToString()));
			return false;
		}

		const double RotationError = 1.0 - FMath::Abs(TaskPose[Bone].GetRotation() | NodePose[Bone].GetRotation());
		if (RotationError > GRotationTolerance)
		{
			AddError(FString::Printf(
				TEXT("Bone %d through the stitch: rotation %s against %s."),
				Bone,
				*TaskPose[Bone].GetRotation().ToString(),
				*NodePose[Bone].GetRotation().ToString()));
			return false;
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FStitchAnimMixerParity_UnsettledStitchStillContributes,
	"MovieScene.AnimMixer.SequenceParity.UnsettledStitchStillContributes",
	UE::MovieScene::Tests::GSequenceParityTestFlags)
bool FStitchAnimMixerParity_UnsettledStitchStillContributes::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;
	using namespace UE::MovieScene::Tests::Stitch;

	FMixerSequenceFixture Fixture;
	if (!Fixture.Setup())
	{
		AddError(Fixture.FailureReason);
		return false;
	}
	ON_SCOPE_EXIT
	{
		Fixture.Teardown();
	};

	USkeletalMeshComponent* Component = Fixture.Actor->GetSkeletalMeshComponent();
	UAnimSequence* TargetAnimation = MakeTestAnimSequence(Fixture.GetSkeleton(), 2.0f, 1);

	TSharedPtr<FMovieSceneStitchAnimEvaluationTask> Task = MakeUnsettledStitchTask(TargetAnimation);

	// The search runs inside the graph update, where a pose history is reachable, so the description
	// has to be published before it has an answer. Resolving here instead published nothing at all,
	// and the section silently produced a reference pose for as long as it played.
	FAnimMixerNodeDescPtr NodeDesc;
	BuildStitchNodeDesc(Task, NodeDesc);

	if (!NodeDesc.IsValid() || !NodeDesc->IsValid())
	{
		AddError(TEXT("A stitch whose match has not settled published no node description."));
		return false;
	}

	TestTrue(
		TEXT("The description carries the stitch node rather than a resolved animation"),
		NodeDesc->GetScriptStruct() == FMovieSceneStitchAnimNodeDesc::StaticStruct());

	// The task is what carries the search inputs and caches its result, so the node has to be given
	// the same one the section keeps rather than a copy of its values.
	TestTrue(
		TEXT("The description carries the section's own task"),
		NodeDesc->Get<FMovieSceneStitchAnimNodeDesc>().AnimTask == Task);

	// Evaluating it must be harmless while the match is outstanding. The node contributes nothing
	// until it has one, rather than a wrong pose or a crash.
	TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> NodeTree = *NodeDesc;
	TArray<FTransform> NodePose;
	EvaluateDesc(Component, MoveTemp(NodeTree), NodePose);

	TestFalse(TEXT("The unsettled stitch resolved a match without a pose history"), Task->MatchedAsset != nullptr);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
