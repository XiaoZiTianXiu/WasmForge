// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMixerComponentTypes.h"
#include "AnimMixerNodes/MovieSceneAnimMixerContainerNode.h"
#include "AnimMixerNodes/MovieSceneLegacyEvalTaskNode.h"
#include "AnimMixerOps/MovieSceneAnimMixerBlendOps.h"
#include "AnimMixerOps/MovieSceneAnimMixerRootMotionOps.h"
#include "AnimMixerStandaloneEvaluation.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "Animation/AnimRootMotionProvider.h"
#include "Components/SkeletalMeshComponent.h"
#include "UAFDataRegistry.h"
#include "Engine/SkeletalMesh.h"
#include "EvaluationVM/EvaluationProgram.h"
#include "EvaluationVM/Tasks/ApplyAdditiveKeyframe.h"
#include "EvaluationVM/Tasks/ExecuteProgram.h"
#include "EvaluationVM/Tasks/NormalizeRotations.h"
#include "EvaluationVM/Tasks/PushReferenceKeyframe.h"
#include "Graph/AnimNext_LODPose.h"
#include "Misc/AutomationTest.h"
#include "MovieSceneRootMotionSection.h"
#include "ReferencePose.h"
#include "Systems/MovieSceneAnimMixerSystem.h"
#include "Systems/MovieSceneRootMotionSystem.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Differential tests between the evaluation-task backend and the anim-op backend.
 *
 * The ops are ports of the tasks, so the only assertion worth making about them is that the two
 * agree. A test that evaluates one backend and compares it against a value written by hand asserts
 * what the author believed the op did, which is exactly what a port that quietly dropped a branch
 * also does - so those tests pass while the backends disagree. Everything here runs both and
 * compares, and compares the root motion attributes as well as the pose, because most of what the
 * mixer does to root motion never reaches a bone until the very last step.
 */
namespace UE::MovieScene::Tests
{

static constexpr EAutomationTestFlags GDifferentialTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

/** Everything a mixer op can leave behind, so a comparison covers the pose and the root motion both. */
struct FBackendResult
{
	TArray<FTransform> Bones;

	/** Every curve the result carries, by name, so a blend that drops or over-weights one is visible. */
	TMap<FName, float> Curves;

	TOptional<FTransform> RootTransform;
	TOptional<float>      RootWeight;
	TOptional<FTransform> RootMotionDelta;
	bool                  bHasAuthoritativeFlag = false;

	bool bEvaluated = false;
};

/** The values a case seeds onto the incoming pose before either backend runs. */
struct FSeededRootMotion
{
	TOptional<FTransform> RootTransform;
	TOptional<float>      RootWeight;
	TOptional<FTransform> RootMotionDelta;
	bool                  bAuthoritative = false;

	/** Written onto bone 0, so an op that reads or restores the root bone can be told apart. */
	FTransform RootBone = FTransform::Identity;

	/**
	 * Bones to animate, by index.
	 *
	 * Keyed rather than fixed at bone 1, because an extraction that simply assumed the first child
	 * would pass every case that only ever animates the first child.
	 */
	TMap<int32, FTransform> AnimatedBones;

	/** Curves to seed, by name, so a masked blend's treatment of them is comparable. */
	TMap<FName, float> Curves;
};

static USkeletalMeshComponent* MakeDifferentialTestMeshComponent()
{
	USkeletalMesh* SkeletalMesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	if (!SkeletalMesh)
	{
		return nullptr;
	}

	USkeletalMeshComponent* Component = NewObject<USkeletalMeshComponent>();
	Component->SetSkeletalMesh(SkeletalMesh);
	return Component;
}

/** Builds the pose both backends are handed, with the case's root motion already on it. */
static bool MakeIncomingPose(
	USkeletalMeshComponent* Component,
	const FSeededRootMotion& Seed,
	FAnimNextGraphLODPose& OutPose)
{
	using namespace UE::UAF;

	const int32 LODLevel = Component->GetPredictedLODLevel();
	FDataHandle RefPoseHandle = FDataRegistry::Get()->GetOrGenerateReferencePose(Component);
	const FReferencePose& RefPose = RefPoseHandle.GetRef<FReferencePose>();

	constexpr bool bSetRefPose = true;
	constexpr bool bAdditive = false;
	OutPose.LODPose = FLODPoseHeap(RefPose, LODLevel, bSetRefPose, bAdditive);

	if (OutPose.LODPose.LocalTransformsView.Num() == 0)
	{
		return false;
	}

	OutPose.LODPose.LocalTransformsView[0] = Seed.RootBone;

	for (const TTuple<int32, FTransform>& AnimatedBone : Seed.AnimatedBones)
	{
		if (AnimatedBone.Key >= 0 && AnimatedBone.Key < OutPose.LODPose.LocalTransformsView.Num())
		{
			OutPose.LODPose.LocalTransformsView[AnimatedBone.Key] = AnimatedBone.Value;
		}
	}

	for (const TTuple<FName, float>& Curve : Seed.Curves)
	{
		OutPose.Curves.Add(Curve.Key, Curve.Value);
	}

	if (Seed.RootTransform.IsSet())
	{
		OutPose.Attributes.Add<FTransformAnimationAttribute>(
			FAnimMixerComponentTypes::RootTransformAttributeId,
			FTransformAnimationAttribute{ Seed.RootTransform.GetValue() });
	}

	if (Seed.RootWeight.IsSet())
	{
		OutPose.Attributes.Add<FFloatAnimationAttribute>(
			FAnimMixerComponentTypes::RootTransformWeightAttributeId,
			FFloatAnimationAttribute{ Seed.RootWeight.GetValue() });
	}

	if (Seed.bAuthoritative)
	{
		OutPose.Attributes.Add<FIntegerAnimationAttribute>(
			FAnimMixerComponentTypes::RootTransformIsAuthoritativeAttributeId,
			FIntegerAnimationAttribute{ 1 });
	}

	if (Seed.RootMotionDelta.IsSet())
	{
		const UE::Anim::FAttributeId DeltaId(
			UE::Anim::IAnimRootMotionProvider::AttributeName, FCompactPoseBoneIndex(0));
		OutPose.Attributes.Add<FTransformAnimationAttribute>(
			DeltaId, FTransformAnimationAttribute{ Seed.RootMotionDelta.GetValue() });
	}

	return true;
}

/** Reads everything comparable back off whichever backend produced it. */
static void ReadBackendResult(FAnimNextGraphLODPose& Evaluated, FBackendResult& OutResult)
{
	OutResult.Bones.SetNum(Evaluated.LODPose.LocalTransformsView.Num());
	Evaluated.LODPose.CopyTransformsTo(OutResult.Bones);

	if (const FTransformAnimationAttribute* Root =
			Evaluated.Attributes.Find<FTransformAnimationAttribute>(FAnimMixerComponentTypes::RootTransformAttributeId))
	{
		OutResult.RootTransform = Root->Value;
	}

	if (const FFloatAnimationAttribute* Weight =
			Evaluated.Attributes.Find<FFloatAnimationAttribute>(FAnimMixerComponentTypes::RootTransformWeightAttributeId))
	{
		OutResult.RootWeight = Weight->Value;
	}

	OutResult.bHasAuthoritativeFlag =
		Evaluated.Attributes.Find<FIntegerAnimationAttribute>(
			FAnimMixerComponentTypes::RootTransformIsAuthoritativeAttributeId) != nullptr;

	const UE::Anim::FAttributeId DeltaId(
		UE::Anim::IAnimRootMotionProvider::AttributeName, FCompactPoseBoneIndex(0));
	if (const FTransformAnimationAttribute* Delta = Evaluated.Attributes.Find<FTransformAnimationAttribute>(DeltaId))
	{
		OutResult.RootMotionDelta = Delta->Value;
	}

	// The mixer's own root values are compared as attributes above. Running a task through the legacy
	// wrapper converts them into and back out of an evaluation VM, which surfaces them as curves as
	// well, so counting them here would compare one backend's conversion against the other's absence
	// of one.
	Evaluated.Curves.ForEachElement(
		[&OutResult](const UE::Anim::FCurveElement& Element)
		{
			const bool bIsMixerRootValue =
				Element.Name == FAnimMixerComponentTypes::RootTransformAttributeId.GetName()
				|| Element.Name == FAnimMixerComponentTypes::RootTransformWeightAttributeId.GetName()
				|| Element.Name == FAnimMixerComponentTypes::RootTransformIsAuthoritativeAttributeId.GetName();

			if (!bIsMixerRootValue)
			{
				OutResult.Curves.Add(Element.Name, Element.Value);
			}
		});

	OutResult.bEvaluated = true;
}

/** Runs one description through the standalone evaluator over a freshly seeded pose. */
static bool EvaluateDesc(
	USkeletalMeshComponent* Component,
	const FSeededRootMotion& Seed,
	TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>&& Desc,
	FBackendResult& OutResult)
{
	using namespace UE::UAF;

	FAnimNextGraphLODPose IncomingPose;
	if (!MakeIncomingPose(Component, Seed, IncomingPose))
	{
		return false;
	}

	TSharedRef<TInstancedStruct<FUAFAnimNodeDesc>> Tree = MakeShared<TInstancedStruct<FUAFAnimNodeDesc>>(MoveTemp(Desc));

	FAnimMixerStandaloneEvaluator Evaluator;

	FAnimMixerStandaloneEvaluateArgs Args;
	Args.NodeDesc = Tree;
	Args.MeshComponent = Component;
	Args.DeltaTime = 1.0f / 30.0f;
	Args.IncomingPose = &IncomingPose;

	FAnimNextGraphLODPose Evaluated;
	if (!Evaluator.Evaluate(Args, Evaluated) || Evaluated.LODPose.LocalTransformsView.Num() == 0)
	{
		return false;
	}

	ReadBackendResult(Evaluated, OutResult);
	return true;
}

/** Wraps a legacy task so it runs through the same evaluator, over the same pose, as the op it replaced. */
template<typename TaskType>
static bool EvaluateTask(
	USkeletalMeshComponent* Component,
	const FSeededRootMotion& Seed,
	const TaskType& Task,
	FBackendResult& OutResult)
{
	// The wrapper is not a modifier, so the pose it consumes has to be produced by a sibling evaluated
	// before it rather than by a child. That is the arrangement a task program runs in anyway.
	FMovieSceneLegacyEvalTaskDesc TaskDesc;
	TaskDesc.Task = MakeShared<TaskType>(Task);
	TaskDesc.NumInputs = 1;
	TaskDesc.NumOutputs = 1;
	TaskDesc.NumPeekedInputs = 0;

	FMovieSceneAnimMixerContainerSlot BaseSlot;
	BaseSlot.Desc.InitializeAs<FMovieSceneMixerBasePoseDesc>();

	FMovieSceneAnimMixerContainerSlot TaskSlot;
	TaskSlot.Desc.InitializeAs<FMovieSceneLegacyEvalTaskDesc>(MoveTemp(TaskDesc));

	FMovieSceneAnimMixerContainerDesc Container;
	Container.Slots.Add(MoveTemp(BaseSlot));
	Container.Slots.Add(MoveTemp(TaskSlot));

	TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc;
	Desc.InitializeAs<FMovieSceneAnimMixerContainerDesc>(MoveTemp(Container));

	return EvaluateDesc(Component, Seed, MoveTemp(Desc), OutResult);
}

static bool TransformsMatch(const FTransform& A, const FTransform& B)
{
	// Opposite sign quaternions are the same rotation, and the mixer carries the root unnormalised
	// until the run is closed, so the rotations are compared as rotations rather than as four numbers.
	const FQuat RotationA = A.GetRotation().GetNormalized();
	const FQuat RotationB = B.GetRotation().GetNormalized();
	const bool bRotationsMatch = FMath::Abs(RotationA | RotationB) >= 1.0f - 1.0e-5f;

	return A.GetTranslation().Equals(B.GetTranslation(), 0.05)
		&& bRotationsMatch
		&& A.GetScale3D().Equals(B.GetScale3D(), 0.01);
}

/**
 * Reports every way the two backends disagreed.
 *
 * Reporting all of them rather than the first keeps a single run informative: a port that dropped a
 * branch usually shows up in the attributes and the pose at once, and seeing both says which.
 */
static void ReportDifferences(
	FAutomationTestBase& Test,
	const FString& CaseName,
	const FBackendResult& TaskResult,
	const FBackendResult& OpResult,
	bool bCompareRootMotionDelta = true)
{
	if (!TaskResult.bEvaluated || !OpResult.bEvaluated)
	{
		Test.AddError(FString::Printf(TEXT("%s: a backend failed to evaluate."), *CaseName));
		return;
	}

	if (TaskResult.Bones.Num() != OpResult.Bones.Num())
	{
		Test.AddError(FString::Printf(TEXT("%s: bone counts differ (task %d, op %d)."),
			*CaseName, TaskResult.Bones.Num(), OpResult.Bones.Num()));
		return;
	}

	for (int32 BoneIndex = 0; BoneIndex < TaskResult.Bones.Num(); ++BoneIndex)
	{
		if (!TransformsMatch(TaskResult.Bones[BoneIndex], OpResult.Bones[BoneIndex]))
		{
			Test.AddError(FString::Printf(TEXT("%s: bone %d differs. Task %s, op %s."),
				*CaseName, BoneIndex,
				*TaskResult.Bones[BoneIndex].ToString(),
				*OpResult.Bones[BoneIndex].ToString()));
		}
	}

	// Presence is compared as well as value. Clearing an attribute to an identity is not the same as
	// taking it off the pose, and every reader downstream tells those two apart.
	if (TaskResult.RootTransform.IsSet() != OpResult.RootTransform.IsSet())
	{
		Test.AddError(FString::Printf(TEXT("%s: the root transform attribute is present on %s only."),
			*CaseName, TaskResult.RootTransform.IsSet() ? TEXT("the task") : TEXT("the op")));
	}
	else if (TaskResult.RootTransform.IsSet()
		&& !TransformsMatch(TaskResult.RootTransform.GetValue(), OpResult.RootTransform.GetValue()))
	{
		Test.AddError(FString::Printf(TEXT("%s: root transform differs. Task %s, op %s."),
			*CaseName,
			*TaskResult.RootTransform.GetValue().ToString(),
			*OpResult.RootTransform.GetValue().ToString()));
	}

	if (TaskResult.RootWeight.IsSet() != OpResult.RootWeight.IsSet())
	{
		Test.AddError(FString::Printf(TEXT("%s: the root weight attribute is present on %s only."),
			*CaseName, TaskResult.RootWeight.IsSet() ? TEXT("the task") : TEXT("the op")));
	}
	else if (TaskResult.RootWeight.IsSet()
		&& !FMath::IsNearlyEqual(TaskResult.RootWeight.GetValue(), OpResult.RootWeight.GetValue(), 0.001f))
	{
		Test.AddError(FString::Printf(TEXT("%s: root weight differs. Task %f, op %f."),
			*CaseName, TaskResult.RootWeight.GetValue(), OpResult.RootWeight.GetValue()));
	}

	if (TaskResult.bHasAuthoritativeFlag != OpResult.bHasAuthoritativeFlag)
	{
		Test.AddError(FString::Printf(TEXT("%s: the authoritative flag is present on %s only."),
			*CaseName, TaskResult.bHasAuthoritativeFlag ? TEXT("the task") : TEXT("the op")));
	}

	// Curves are compared by presence as well as value, because a blend that never reached them shows
	// up as a curve one side carries and the other does not.
	for (const TTuple<FName, float>& TaskCurve : TaskResult.Curves)
	{
		const float* OpCurve = OpResult.Curves.Find(TaskCurve.Key);
		if (!OpCurve)
		{
			Test.AddError(FString::Printf(TEXT("%s: curve %s is present on the task only."),
				*CaseName, *TaskCurve.Key.ToString()));
		}
		else if (!FMath::IsNearlyEqual(TaskCurve.Value, *OpCurve, 0.001f))
		{
			Test.AddError(FString::Printf(TEXT("%s: curve %s differs. Task %f, op %f."),
				*CaseName, *TaskCurve.Key.ToString(), TaskCurve.Value, *OpCurve));
		}
	}

	for (const TTuple<FName, float>& OpCurve : OpResult.Curves)
	{
		if (!TaskResult.Curves.Find(OpCurve.Key))
		{
			Test.AddError(FString::Printf(TEXT("%s: curve %s is present on the op only."),
				*CaseName, *OpCurve.Key.ToString()));
		}
	}

	if (!bCompareRootMotionDelta)
	{
		return;
	}

	if (TaskResult.RootMotionDelta.IsSet() != OpResult.RootMotionDelta.IsSet())
	{
		Test.AddError(FString::Printf(TEXT("%s: the root motion delta is present on %s only."),
			*CaseName, TaskResult.RootMotionDelta.IsSet() ? TEXT("the task") : TEXT("the op")));
	}
	else if (TaskResult.RootMotionDelta.IsSet()
		&& !TransformsMatch(TaskResult.RootMotionDelta.GetValue(), OpResult.RootMotionDelta.GetValue()))
	{
		Test.AddError(FString::Printf(TEXT("%s: root motion delta differs. Task %s, op %s."),
			*CaseName,
			*TaskResult.RootMotionDelta.GetValue().ToString(),
			*OpResult.RootMotionDelta.GetValue().ToString()));
	}
}

/** Root motion data standing in for a bound component, with the mesh offset a case wants to exercise. */
static TSharedPtr<FMovieSceneMixerRootMotionComponentData> MakeRootMotionData(
	EMovieSceneRootMotionDestination Destination,
	const FTransform& ActorTransform,
	const FTransform& ComponentToActor,
	bool bComponentSpaceRoot)
{
	TSharedPtr<FMovieSceneMixerRootMotionComponentData> Data =
		MakeShared<FMovieSceneMixerRootMotionComponentData>();

	Data->RootDestination = Destination;
	Data->ActorTransform = ActorTransform;
	Data->ComponentToActorTransform = ComponentToActor;
	Data->bComponentSpaceRoot = bComponentSpaceRoot;

	return Data;
}

} // namespace UE::MovieScene::Tests

/**
 * Every space conversion, including the ones a mesh offset needs.
 *
 * The conversion op is where a port is easiest to get wrong, because each conversion is an
 * independent branch and dropping one is invisible until a sequence happens to ask for it. The
 * mesh-offset cases matter most: they are only reached when the destination is the actor, so a rig
 * whose mesh sits square with its root never exercises them.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerDifferential_RootMotionSpaceConversions,
	"MovieScene.AnimMixer.Differential.RootMotionSpaceConversions",
	UE::MovieScene::Tests::GDifferentialTestFlags)
bool FAnimMixerDifferential_RootMotionSpaceConversions::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	USkeletalMeshComponent* Component = MakeDifferentialTestMeshComponent();
	if (!Component)
	{
		AddError(TEXT("No engine skeletal mesh available, so neither backend could be exercised."));
		return false;
	}

	using ESpaceConversions = FAnimNextConvertRootMotionToWorldSpaceTask::ESpaceConversions;

	// A mesh rotated a quarter turn from its actor and lifted off the ground, which is the ordinary
	// character arrangement and the one that tells an inverse-rotation branch apart from a no-op.
	const FTransform ComponentToActor(FQuat(FVector::UpVector, HALF_PI), FVector(0.0, 0.0, -90.0));
	const FTransform ActorTransform(FQuat(FVector::UpVector, PI / 6.0), FVector(400.0, -250.0, 0.0));
	const FTransform TransformOrigin(FQuat::Identity, FVector(1000.0, 0.0, 0.0));

	FSeededRootMotion Seed;
	Seed.RootTransform = FTransform(FQuat(FVector::UpVector, PI / 4.0), FVector(50.0, 20.0, 10.0));
	Seed.RootWeight = 1.0f;

	struct FConversionCase
	{
		const TCHAR*      Name;
		ESpaceConversions Conversions;
		bool              bComponentSpaceRoot = false;
	};

	// RootOffsetOrigin and AnimSpaceAccumulatedTransform are deliberately non-trivial below, because
	// the offset conjugation and the anchor only differ from a naive multiply when they are.
	const FConversionCase Cases[] =
	{
		{ TEXT("None"),                          ESpaceConversions::None },
		{ TEXT("AnimationToWorld"),              ESpaceConversions::AnimationToWorld },
		{ TEXT("TransformOriginToWorld"),        ESpaceConversions::TransformOriginToWorld },
		{ TEXT("ComponentToActorRotation"),      ESpaceConversions::ComponentToActorRotation },
		{ TEXT("RootTransformOffset"),           ESpaceConversions::RootTransformOffset },
		{ TEXT("RootTransformOverride"),         ESpaceConversions::RootTransformOverride },
		{ TEXT("BoneMatchOffset"),               ESpaceConversions::BoneMatchOffset },
		{ TEXT("WorldCompensation_ComponentSpaceRoot"), ESpaceConversions::WorldSpaceComponentTransformCompensation, true },
		{ TEXT("WorldCompensation_ActorSpaceRoot"),     ESpaceConversions::WorldSpaceComponentTransformCompensation, false },
		{ TEXT("MeshOffset_ActorDestination"),
			ESpaceConversions::ComponentToActorRotation
			| ESpaceConversions::AnimationToWorld
			| ESpaceConversions::WorldSpaceComponentTransformCompensation },
		{ TEXT("OffsetThenOrigin"),
			ESpaceConversions::RootTransformOffset | ESpaceConversions::TransformOriginToWorld },
		{ TEXT("OverrideThenOffsetThenWorld"),
			ESpaceConversions::RootTransformOverride
			| ESpaceConversions::RootTransformOffset
			| ESpaceConversions::AnimationToWorld },
	};

	for (const FConversionCase& Case : Cases)
	{
		TSharedPtr<FMovieSceneMixerRootMotionComponentData> RootMotionData = MakeRootMotionData(
			EMovieSceneRootMotionDestination::Actor, ActorTransform, ComponentToActor, Case.bComponentSpaceRoot);

		FAnimNextConvertRootMotionToWorldSpaceTask Task;
		Task.WeakRootMotionData = RootMotionData;
		Task.Conversions = Case.Conversions;
		Task.TransformOrigin = TransformOrigin;
		Task.RootTransform = FTransform(FQuat(FVector::UpVector, -PI / 3.0), FVector(0.0, 300.0, 0.0));
		Task.RootOffsetOrigin = FVector(15.0, -40.0, 0.0);
		Task.AnimSpaceAccumulatedTransform = FTransform(FQuat(FVector::UpVector, PI / 8.0), FVector(5.0, 5.0, 0.0));
		Task.InitialAnimRootTransform = FTransform(FQuat::Identity, FVector(2.0, -3.0, 0.0));
		Task.BoneMatchTransform = FTransform(FQuat(FVector::UpVector, PI / 5.0), FVector(-7.0, 11.0, 0.0));

		FMovieSceneConvertRootMotionToWorldSpaceOpDesc OpDesc;
		OpDesc.Settings.WeakRootMotionData = RootMotionData;
		OpDesc.Settings.Conversions = Case.Conversions;
		OpDesc.Settings.TransformOrigin = Task.TransformOrigin;
		OpDesc.Settings.RootTransform = Task.RootTransform;
		OpDesc.Settings.RootOffsetOrigin = Task.RootOffsetOrigin;
		OpDesc.Settings.AnimSpaceAccumulatedTransform = Task.AnimSpaceAccumulatedTransform;
		OpDesc.Settings.InitialAnimRootTransform = Task.InitialAnimRootTransform;
		OpDesc.Settings.BoneMatchTransform = Task.BoneMatchTransform;
		OpDesc.Input.InitializeAs<FMovieSceneMixerBasePoseDesc>();

		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> OpTree;
		OpTree.InitializeAs<FMovieSceneConvertRootMotionToWorldSpaceOpDesc>(MoveTemp(OpDesc));

		FBackendResult TaskResult;
		FBackendResult OpResult;

		if (!EvaluateTask(Component, Seed, Task, TaskResult)
			|| !EvaluateDesc(Component, Seed, MoveTemp(OpTree), OpResult))
		{
			AddError(FString::Printf(TEXT("Conversion case %s did not evaluate."), Case.Name));
			continue;
		}

		ReportDifferences(*this, FString::Printf(TEXT("Convert[%s]"), Case.Name), TaskResult, OpResult);
	}

	return true;
}

/**
 * Every root motion destination, forced and authored, with and without an authoritative pose.
 *
 * The forced-root-bone path is what a bus mixer and a bake both take, and it is the path where the
 * op has to take attributes off the pose rather than blank them, so the destination matrix is worth
 * running against a pose that already carries every attribute a mixer can produce.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerDifferential_RootMotionDestinations,
	"MovieScene.AnimMixer.Differential.RootMotionDestinations",
	UE::MovieScene::Tests::GDifferentialTestFlags)
bool FAnimMixerDifferential_RootMotionDestinations::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	USkeletalMeshComponent* Component = MakeDifferentialTestMeshComponent();
	if (!Component)
	{
		AddError(TEXT("No engine skeletal mesh available, so neither backend could be exercised."));
		return false;
	}

	const FTransform ComponentToActor(FQuat(FVector::UpVector, HALF_PI), FVector(0.0, 0.0, -90.0));
	const FTransform ActorTransform(FQuat(FVector::UpVector, PI / 6.0), FVector(400.0, -250.0, 0.0));

	const EMovieSceneRootMotionDestination Destinations[] =
	{
		EMovieSceneRootMotionDestination::RootBone,
		EMovieSceneRootMotionDestination::Component,
		EMovieSceneRootMotionDestination::Actor,
		EMovieSceneRootMotionDestination::Attribute,
		EMovieSceneRootMotionDestination::Discard,
	};

	for (EMovieSceneRootMotionDestination Destination : Destinations)
	{
		for (bool bForceRootBone : { false, true })
		{
			for (bool bAuthoritative : { false, true })
			{
				TSharedPtr<FMovieSceneMixerRootMotionComponentData> RootMotionData =
					MakeRootMotionData(Destination, ActorTransform, ComponentToActor, false);

				FSeededRootMotion Seed;
				Seed.RootTransform = FTransform(FQuat(FVector::UpVector, PI / 4.0), FVector(50.0, 20.0, 10.0));
				Seed.RootWeight = 1.0f;
				Seed.bAuthoritative = bAuthoritative;
				Seed.RootMotionDelta = FTransform(FQuat::Identity, FVector(3.0, 1.0, 0.0));

				FAnimNextStoreRootTransformTask Task =
					FAnimNextStoreRootTransformTask::Make(RootMotionData, false, false);
				Task.bForceRootBoneDestination = bForceRootBone;

				FMovieSceneStoreRootTransformOpDesc OpDesc;
				OpDesc.WeakRootMotionData = RootMotionData;
				OpDesc.bForceRootBoneDestination = bForceRootBone;
				OpDesc.Input.InitializeAs<FMovieSceneMixerBasePoseDesc>();

				TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> OpTree;
				OpTree.InitializeAs<FMovieSceneStoreRootTransformOpDesc>(MoveTemp(OpDesc));

				FBackendResult TaskResult;
				FBackendResult OpResult;

				if (!EvaluateTask(Component, Seed, Task, TaskResult)
					|| !EvaluateDesc(Component, Seed, MoveTemp(OpTree), OpResult))
				{
					AddError(TEXT("A store destination case did not evaluate."));
					continue;
				}

				const FString CaseName = FString::Printf(
					TEXT("Store[dest=%d forced=%d authoritative=%d]"),
					static_cast<int32>(Destination), bForceRootBone ? 1 : 0, bAuthoritative ? 1 : 0);

				ReportDifferences(*this, CaseName, TaskResult, OpResult);
			}
		}
	}

	return true;
}

/**
 * Both root motion sources, including the rigs where the first animated child is not bone 1.
 *
 * Extraction from a child has to take the difference from the rest pose and put the rest pose back,
 * so a case where the child has a non-identity reference transform is the one that tells a real
 * extraction from one that treats the skeleton's own shape as locomotion.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerDifferential_ExtractRootMotionSources,
	"MovieScene.AnimMixer.Differential.ExtractRootMotionSources",
	UE::MovieScene::Tests::GDifferentialTestFlags)
bool FAnimMixerDifferential_ExtractRootMotionSources::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	USkeletalMeshComponent* Component = MakeDifferentialTestMeshComponent();
	if (!Component)
	{
		AddError(TEXT("No engine skeletal mesh available, so neither backend could be exercised."));
		return false;
	}

	struct FExtractCase
	{
		const TCHAR*                Name;
		EMovieSceneRootMotionSource Source;
		FTransform                  RootBone;
		TMap<int32, FTransform>     AnimatedBones;
	};

	const FTransform MovingChild(FQuat(FVector::UpVector, PI / 3.0), FVector(35.0, -12.0, 90.0));
	const FTransform StillChild(FQuat::Identity, FVector::ZeroVector);
	const FTransform MovingRoot(FQuat(FVector::UpVector, PI / 7.0), FVector(20.0, 40.0, 0.0));

	// A rig whose first child does not move is the case that separates a real search from one that
	// assumed the answer: the motion is further down, so anything reading a fixed index finds nothing.
	const FExtractCase Cases[] =
	{
		{ TEXT("RootBone"),                      EMovieSceneRootMotionSource::RootBone,           MovingRoot, {} },
		{ TEXT("RootBone_Identity"),             EMovieSceneRootMotionSource::RootBone,           FTransform::Identity, {} },
		{ TEXT("FirstAnimatedChild"),            EMovieSceneRootMotionSource::FirstAnimatedChild, FTransform::Identity, { { 1, MovingChild } } },
		{ TEXT("FirstAnimatedChild_StillChild"), EMovieSceneRootMotionSource::FirstAnimatedChild, MovingRoot, { { 1, StillChild } } },
		{ TEXT("FirstAnimatedChild_MovingRoot"), EMovieSceneRootMotionSource::FirstAnimatedChild, MovingRoot, { { 1, MovingChild } } },
		{ TEXT("FirstAnimatedChild_SecondMoves"),EMovieSceneRootMotionSource::FirstAnimatedChild, FTransform::Identity, { { 1, StillChild }, { 2, MovingChild } } },
		{ TEXT("FirstAnimatedChild_NoneMove"),   EMovieSceneRootMotionSource::FirstAnimatedChild, MovingRoot, { { 1, StillChild }, { 2, StillChild } } },
	};

	for (const FExtractCase& Case : Cases)
	{
		FSeededRootMotion Seed;
		Seed.RootBone = Case.RootBone;
		Seed.AnimatedBones = Case.AnimatedBones;

		const FAnimNextExtractRootMotionTask Task = FAnimNextExtractRootMotionTask::Make(Case.Source);

		FMovieSceneExtractRootMotionOpDesc OpDesc;
		OpDesc.Source = Case.Source;
		OpDesc.Input.InitializeAs<FMovieSceneMixerBasePoseDesc>();

		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> OpTree;
		OpTree.InitializeAs<FMovieSceneExtractRootMotionOpDesc>(MoveTemp(OpDesc));

		FBackendResult TaskResult;
		FBackendResult OpResult;

		if (!EvaluateTask(Component, Seed, Task, TaskResult)
			|| !EvaluateDesc(Component, Seed, MoveTemp(OpTree), OpResult))
		{
			AddError(FString::Printf(TEXT("Extraction case %s did not evaluate."), Case.Name));
			continue;
		}

		ReportDifferences(*this, FString::Printf(TEXT("Extract[%s]"), Case.Name), TaskResult, OpResult);
	}

	return true;
}

/**
 * The intra-layer weighted average, which is where the two backends most easily drift apart.
 *
 * Each contribution seeds its own root transform, is scaled into the average, and the run is closed
 * by the normalize step. Two contributions at even weights with different yaw is the arrangement
 * that tells a true weighted average from a chain that renormalises at every step: the two agree on
 * translation either way and differ only in the direction the character ends up facing.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerDifferential_WeightedAverageChain,
	"MovieScene.AnimMixer.Differential.WeightedAverageChain",
	UE::MovieScene::Tests::GDifferentialTestFlags)
bool FAnimMixerDifferential_WeightedAverageChain::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;
	using namespace UE::UAF;

	USkeletalMeshComponent* Component = MakeDifferentialTestMeshComponent();
	if (!Component)
	{
		AddError(TEXT("No engine skeletal mesh available, so neither backend could be exercised."));
		return false;
	}

	struct FContribution
	{
		FTransform Root;
		float      Scale;
	};

	// Weights that sum to one, so the average is a genuine blend rather than a scale.
	const FContribution Contributions[] =
	{
		{ FTransform(FQuat(FVector::UpVector, -PI / 3.0), FVector(10.0, 0.0, 0.0)), 0.5f },
		{ FTransform(FQuat(FVector::UpVector,  PI / 3.0), FVector(0.0, 40.0, 0.0)), 0.5f },
	};

	FSeededRootMotion Seed;

	// The tree side: each contribution sets its own root, then accumulates into the running total.
	FMovieSceneAnimMixerContainerDesc OpContainer;
	{
		FMovieSceneSetRootTransformAttributeOpDesc FirstRoot;
		FirstRoot.Transform = Contributions[0].Root;
		FirstRoot.Input.InitializeAs<FMovieSceneMixerBasePoseDesc>();

		FMovieSceneBlendOverwriteOpDesc Overwrite;
		Overwrite.Scale = Contributions[0].Scale;
		Overwrite.Input.InitializeAs<FMovieSceneSetRootTransformAttributeOpDesc>(MoveTemp(FirstRoot));

		FMovieSceneAnimMixerContainerSlot FirstSlot;
		FirstSlot.Desc.InitializeAs<FMovieSceneBlendOverwriteOpDesc>(MoveTemp(Overwrite));

		FMovieSceneSetRootTransformAttributeOpDesc SecondRoot;
		SecondRoot.Transform = Contributions[1].Root;
		SecondRoot.Input.InitializeAs<FMovieSceneMixerBasePoseDesc>();

		FMovieSceneAccumulateOpDesc Accumulate;
		Accumulate.Scale = Contributions[1].Scale;
		Accumulate.Input.InitializeAs<FMovieSceneSetRootTransformAttributeOpDesc>(MoveTemp(SecondRoot));

		FMovieSceneAnimMixerContainerSlot SecondSlot;
		SecondSlot.Desc.InitializeAs<FMovieSceneAccumulateOpDesc>(MoveTemp(Accumulate));

		OpContainer.Slots.Add(MoveTemp(FirstSlot));
		OpContainer.Slots.Add(MoveTemp(SecondSlot));
	}

	FMovieSceneSanitizeOpDesc OpSanitize;
	OpSanitize.Input.InitializeAs<FMovieSceneAnimMixerContainerDesc>(MoveTemp(OpContainer));

	TInstancedStruct<FUAFAnimNodeDesc> OpTree;
	OpTree.InitializeAs<FMovieSceneSanitizeOpDesc>(MoveTemp(OpSanitize));

	// The program side: the same steps as a flat list of tasks, run through a legacy-task node so both
	// go through one evaluator over one pose.
	TSharedPtr<UE::UAF::FEvaluationProgram> Program = MakeShared<UE::UAF::FEvaluationProgram>();
	Program->AppendTask(FAnimNextSetRootTransformAttributeTask::Make(Contributions[0].Root));
	Program->AppendTask(FMovieSceneBlendOverwriteAbsoluteTask::Make(Contributions[0].Scale));

	// The second contribution is its own pose, matching the slot the tree gives it. Without this the
	// program would accumulate the first contribution into itself and the two sides would not be comparable.
	Program->AppendTask(FAnimNextPushReferenceKeyframeTask::MakeFromSkeleton());
	Program->AppendTask(FAnimNextSetRootTransformAttributeTask::Make(Contributions[1].Root));
	Program->AppendTask(FMovieSceneAccumulateAbsoluteBlendTask::Make(Contributions[1].Scale));
	Program->AppendTask(FMovieSceneNormalizeRotationsWithRootMotionTask());

	FAnimNextExecuteProgramTask ExecuteTask;
	ExecuteTask.Program = Program;

	FBackendResult TaskResult;
	FBackendResult OpResult;

	if (!EvaluateTask(Component, Seed, ExecuteTask, TaskResult)
		|| !EvaluateDesc(Component, Seed, MoveTemp(OpTree), OpResult))
	{
		AddError(TEXT("The weighted average chain did not evaluate on both backends."));
		return false;
	}

	// The second contribution comes from a reference pose on both sides, but the two are not the same
	// pose: a reference keyframe carries no attributes at all, while a base pose node carries every
	// attribute the named set declares. The upstream root motion delta is therefore present on one
	// side and absent on the other before either backend has done anything, so it is not comparable
	// here. Every other case in this file feeds both backends the same attributes and does compare it.
	constexpr bool bCompareRootMotionDelta = false;
	ReportDifferences(*this, TEXT("WeightedAverageChain"), TaskResult, OpResult, bCompareRootMotionDelta);

	// An even blend of two opposed yaws resolves to neither of them, which is what a chain that
	// renormalises as it goes cannot produce.
	if (OpResult.RootTransform.IsSet())
	{
		const FQuat Blended = OpResult.RootTransform.GetValue().GetRotation();
		TestFalse(
			TEXT("An even average of two roots does not resolve to the first contributor"),
			Blended.Equals(Contributions[0].Root.GetRotation(), 0.01));
		TestFalse(
			TEXT("An even average of two roots does not resolve to the second contributor"),
			Blended.Equals(Contributions[1].Root.GetRotation(), 0.01));
	}

	return true;
}

/**
 * A base pose that adopts the pose already on the evaluation stack, which is how the mixer layers
 * over a host with no explicit external pose. Only the base pose seeded at the tree's root can adopt
 * it, so this compares an adopting tree against one that does not.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerDifferential_AdoptedIncomingPose,
	"MovieScene.AnimMixer.Differential.AdoptedIncomingPose",
	UE::MovieScene::Tests::GDifferentialTestFlags)
bool FAnimMixerDifferential_AdoptedIncomingPose::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;
	using namespace UE::UAF;

	USkeletalMeshComponent* Component = MakeDifferentialTestMeshComponent();
	if (!Component)
	{
		AddError(TEXT("No engine skeletal mesh available, so the backend could not be exercised."));
		return false;
	}

	const FTransform AnimatedBone(FQuat(FVector::UpVector, PI / 4.0), FVector(0.0, 0.0, 17.0));

	FSeededRootMotion Seed;
	Seed.AnimatedBones.Add(1, AnimatedBone);

	// Two contributions at full weight in a container, which is not divided by its accumulated weight
	// until the run closes. The first is handed the incoming pose directly; the second reads it off the
	// stack only if it adopts. So an adopting second contribution doubles the pose, and one that does
	// not leaves it at once the pose.
	auto MakeTree = [](bool bSecondAdopts)
	{
		FMovieSceneBlendOverwriteOpDesc Overwrite;
		Overwrite.Scale.SetConstantValue(1.0f);
		Overwrite.Input.InitializeAs<FMovieSceneMixerBasePoseDesc>();

		FMovieSceneAnimMixerContainerSlot FirstSlot;
		FirstSlot.Desc.InitializeAs<FMovieSceneBlendOverwriteOpDesc>(MoveTemp(Overwrite));

		FMovieSceneMixerBasePoseDesc AdoptingBase;
		AdoptingBase.bAdoptsIncomingPose = bSecondAdopts;

		FMovieSceneAccumulateOpDesc Accumulate;
		Accumulate.Scale.SetConstantValue(1.0f);
		Accumulate.Input.InitializeAs<FMovieSceneMixerBasePoseDesc>(MoveTemp(AdoptingBase));

		FMovieSceneAnimMixerContainerSlot SecondSlot;
		SecondSlot.Desc.InitializeAs<FMovieSceneAccumulateOpDesc>(MoveTemp(Accumulate));

		FMovieSceneAnimMixerContainerDesc Container;
		Container.Slots.Add(MoveTemp(FirstSlot));
		Container.Slots.Add(MoveTemp(SecondSlot));

		FMovieSceneSanitizeOpDesc Sanitize;
		Sanitize.Input.InitializeAs<FMovieSceneAnimMixerContainerDesc>(MoveTemp(Container));

		TInstancedStruct<FUAFAnimNodeDesc> Tree;
		Tree.InitializeAs<FMovieSceneSanitizeOpDesc>(MoveTemp(Sanitize));
		return Tree;
	};

	FBackendResult Adopted;
	FBackendResult NotAdopted;
	if (!EvaluateDesc(Component, Seed, MakeTree(true), Adopted)
		|| !EvaluateDesc(Component, Seed, MakeTree(false), NotAdopted))
	{
		AddError(TEXT("AdoptedIncomingPose: a tree failed to evaluate."));
		return false;
	}

	if (Adopted.Bones.Num() <= 1 || NotAdopted.Bones.Num() <= 1)
	{
		AddError(TEXT("AdoptedIncomingPose: the test mesh has too few bones to compare."));
		return false;
	}

	const FTransform TwiceTheBone(
		AnimatedBone.GetRotation(),
		AnimatedBone.GetTranslation() * 2.0,
		AnimatedBone.GetScale3D() * 2.0);

	if (!TransformsMatch(Adopted.Bones[1], TwiceTheBone))
	{
		AddError(FString::Printf(
			TEXT("AdoptedIncomingPose: bone 1 is %s, expected the adopted pose accumulated twice, %s."),
			*Adopted.Bones[1].ToString(), *TwiceTheBone.ToString()));
	}

	TestFalse(
		TEXT("A base pose that does not adopt contributes nothing, so the run does not double"),
		TransformsMatch(NotAdopted.Bones[1], TwiceTheBone));

	return true;
}

/**
 * The additive and accumulate ops on the inputs that are not the ordinary two.
 *
 * Both delegate their pose work to a stock UAF op whose degenerate-input behaviour differs from the
 * task's, so the cases with nothing to blend against are the ones worth running rather than the
 * healthy one.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerDifferential_DegenerateBlendInputs,
	"MovieScene.AnimMixer.Differential.DegenerateBlendInputs",
	UE::MovieScene::Tests::GDifferentialTestFlags)
bool FAnimMixerDifferential_DegenerateBlendInputs::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;
	using namespace UE::UAF;

	USkeletalMeshComponent* Component = MakeDifferentialTestMeshComponent();
	if (!Component)
	{
		AddError(TEXT("No engine skeletal mesh available, so neither backend could be exercised."));
		return false;
	}

	FSeededRootMotion Seed;
	Seed.RootTransform = FTransform(FQuat(FVector::UpVector, PI / 4.0), FVector(50.0, 20.0, 10.0));
	Seed.RootWeight = 1.0f;

	// A run holding a single contribution is deliberately not exercised here: an accumulate declares
	// two inputs, and a tree that gives it one trips UAF's own arity validation rather than producing
	// a pose. That shape only ever exists in a task program, so it is not a difference between the
	// backends so much as an arrangement the tree cannot hold.

	// A layer that is not actually additive handed to an additive blend, at a weight that would show
	// up if either backend applied it. The layer is a reference pose on both sides, so the two are
	// given the same thing rather than one getting the seeded pose and the other the bind pose.
	{
		FMovieSceneAnimMixerContainerSlot BaseSlot;
		BaseSlot.Desc.InitializeAs<FMovieSceneMixerBasePoseDesc>();

		FMovieSceneApplyAdditiveOpDesc Additive;
		Additive.Weight = 0.5f;
		Additive.Input.InitializeAs<FMovieSceneReferencePoseDesc>();

		FMovieSceneAnimMixerContainerSlot AdditiveSlot;
		AdditiveSlot.Desc.InitializeAs<FMovieSceneApplyAdditiveOpDesc>(MoveTemp(Additive));

		FMovieSceneAnimMixerContainerDesc Container;
		Container.Slots.Add(MoveTemp(BaseSlot));
		Container.Slots.Add(MoveTemp(AdditiveSlot));

		TInstancedStruct<FUAFAnimNodeDesc> OpTree;
		OpTree.InitializeAs<FMovieSceneAnimMixerContainerDesc>(MoveTemp(Container));

		TSharedPtr<UE::UAF::FEvaluationProgram> Program = MakeShared<UE::UAF::FEvaluationProgram>();
		Program->AppendTask(FAnimNextPushReferenceKeyframeTask::MakeFromSkeleton());
		Program->AppendTask(FAnimNextApplyAdditiveKeyframeTask::Make(0.5f));

		FAnimNextExecuteProgramTask ExecuteTask;
		ExecuteTask.Program = Program;

		FBackendResult TaskResult;
		FBackendResult OpResult;

		if (EvaluateTask(Component, Seed, ExecuteTask, TaskResult)
			&& EvaluateDesc(Component, Seed, MoveTemp(OpTree), OpResult))
		{
			ReportDifferences(*this, TEXT("Additive[NonAdditiveLayer]"), TaskResult, OpResult);
		}
		else
		{
			AddError(TEXT("The non-additive layer case did not evaluate."));
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
