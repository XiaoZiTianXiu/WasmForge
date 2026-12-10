// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Systems/MovieSceneAnimMixerLegacyTaskSystem.h"

#include "AnimMixerNodes/MovieSceneAnimBusReadNode.h"
#include "AnimMixerNodes/MovieSceneLegacyEvalTaskNode.h"
#include "Systems/MovieSceneAnimBusSystem.h"
#include "EntitySystem/MovieSceneEntitySystemLinker.h"
#include "EntitySystem/MovieSceneEntitySystemTask.h"
#include "Systems/MovieSceneAnimMixerSystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneAnimMixerLegacyTaskSystem)

namespace UE::MovieScene
{

void UpgradeLegacyTaskToNodeDesc(
	const TSharedPtr<FAnimNextEvaluationTask>& LegacyTask,
	FAnimMixerNodeDescPtr& OutNodeDesc)
{
	if (!LegacyTask.IsValid())
	{
		// A section that stops contributing has to stop being mixed, rather than leaving the last
		// pose it produced in the blend.
		OutNodeDesc.Reset();
		return;
	}

	// A bus read has a description of its own, which evaluates the writing mixer's tree in place.
	// Wrapping the task instead would run that mixer's program in a VM of its own, off to one side.
	if (LegacyTask->GetStruct() == FMovieSceneAnimBusReadTask::StaticStruct())
	{
		const FMovieSceneAnimBusReadTask& BusRead = static_cast<const FMovieSceneAnimBusReadTask&>(*LegacyTask);

		if (OutNodeDesc.IsValid())
		{
			if (FMovieSceneAnimBusReadDesc* Existing = OutNodeDesc->GetMutablePtr<FMovieSceneAnimBusReadDesc>())
			{
				Existing->BusName = BusRead.BusName;
				Existing->BoundObjectKey = BusRead.BoundObjectKey;
				Existing->MixerSystem = BusRead.MixerSystem;
				return;
			}
		}

		FMovieSceneAnimBusReadDesc NewBusDesc;
		NewBusDesc.BusName = BusRead.BusName;
		NewBusDesc.BoundObjectKey = BusRead.BoundObjectKey;
		NewBusDesc.MixerSystem = BusRead.MixerSystem;

		TSharedRef<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>> WrappedBus =
			MakeShared<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>>();
		WrappedBus->InitializeAs<FMovieSceneAnimBusReadDesc>(MoveTemp(NewBusDesc));
		OutNodeDesc = WrappedBus;
		return;
	}

	if (OutNodeDesc.IsValid())
	{
		if (FMovieSceneLegacyEvalTaskDesc* Existing = OutNodeDesc->GetMutablePtr<FMovieSceneLegacyEvalTaskDesc>())
		{
			if (Existing->Task == LegacyTask)
			{
				return;
			}

			Existing->Task = LegacyTask;
			return;
		}

		// A section that describes itself has already written what it wants evaluated. Wrapping its
		// task on top would throw that away and quietly put the section back on the legacy path.
		return;
	}

	FMovieSceneLegacyEvalTaskDesc NewDesc;
	NewDesc.Task = LegacyTask;

	// Initialize as the concrete type, or the description slices down to the base and stops being a
	// legacy task wrapper at all.
	TSharedRef<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>> Wrapped =
		MakeShared<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>>();
	Wrapped->InitializeAs<FMovieSceneLegacyEvalTaskDesc>(MoveTemp(NewDesc));
	OutNodeDesc = Wrapped;
}

/** Fills in the node description for every entity that carries an evaluation task. */
struct FUpgradeLegacyTasks
{
	static void ForEachEntity(
		TSharedPtr<FAnimNextEvaluationTask> LegacyTask,
		FAnimMixerNodeDescPtr& OutNodeDesc)
	{
		UpgradeLegacyTaskToNodeDesc(LegacyTask, OutNodeDesc);
	}
};

} // namespace UE::MovieScene

UMovieSceneAnimMixerLegacyTaskSystem::UMovieSceneAnimMixerLegacyTaskSystem(const FObjectInitializer& ObjInit)
	: Super(ObjInit)
{
	using namespace UE::MovieScene;

	FAnimMixerComponentTypes* AnimMixerComponents = FAnimMixerComponentTypes::Get();

	RelevantComponent = AnimMixerComponents->Task;

	Phase = ESystemPhase::Scheduling;

	if (HasAnyFlags(RF_ClassDefaultObject))
	{
		DefineImplicitPrerequisite(GetClass(), UMovieSceneAnimMixerSystem::StaticClass());
	}
}

void UMovieSceneAnimMixerLegacyTaskSystem::OnSchedulePersistentTasks(UE::MovieScene::IEntitySystemScheduler* TaskScheduler)
{
	using namespace UE::MovieScene;

	FAnimMixerComponentTypes* AnimMixerComponents = FAnimMixerComponentTypes::Get();

	FEntityTaskBuilder()
		.Read(AnimMixerComponents->Task)
		.Write(AnimMixerComponents->NodeDesc)
		.Schedule_PerEntity<FUpgradeLegacyTasks>(&Linker->EntityManager, TaskScheduler);
}
