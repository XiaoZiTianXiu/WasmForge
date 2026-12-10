// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineGeneratorEntitySystem.h"
#include "AnimGenOfflineGeneratorComponentTypes.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimMixerComponentTypes.h"
#include "AnimMixerDescReconcile.h"
#include "AnimMixerNodes/MovieSceneSequencerPlayerNode.h"
#include "AnimMixerOps/MovieSceneAnimMixerRootMotionOps.h"
#include "EntitySystem/MovieSceneEvalTimeSystem.h"
#include "EntitySystem/MovieSceneBoundObjectInstantiator.h"
#include "EntitySystem/MovieSceneBoundSceneComponentInstantiator.h"
#include "EntitySystem/MovieScenePreAnimatedStateSystem.h"
#include "EntitySystem/Interrogation/MovieSceneInterrogationLinker.h"
#include "EntitySystem/MovieSceneInstanceRegistry.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGenOfflineGeneratorEntitySystem)

namespace UE::AnimGenOffline
{
	struct FAnimGenOfflineGeneratorUpdateTask
	{
		const UMovieSceneEntitySystemLinker* EntityLinker;

		explicit FAnimGenOfflineGeneratorUpdateTask(const UMovieSceneEntitySystemLinker* InLinker)
			: EntityLinker(InLinker)
		{
		}

		void ForEachAllocation(
			const UE::MovieScene::FEntityAllocationProxy AllocationProxy,
			UE::MovieScene::TRead<UE::MovieScene::FInstanceHandle> InstanceHandles,
			UE::MovieScene::TRead<FAnimGenOfflineGeneratorComponentData> Generators,
			UE::MovieScene::TRead<UObject*> BoundObjects,
			UE::MovieScene::TReadOptional<FFrameTime> OptionalEvalTimes,
			UE::MovieScene::TWrite<TSharedPtr<FAnimNextEvaluationTask>> EvalTask,
			UE::MovieScene::TWrite<UE::MovieScene::FAnimMixerNodeDescPtr> NodeDesc) const
		{
			using namespace UE::MovieScene;

			const FEntityAllocation* Allocation = AllocationProxy.GetAllocation();
			const int32 Num = Allocation->Num();
			for (int32 Index = 0; Index < Num; ++Index)
			{
				const FInstanceHandle& InstanceHandle(InstanceHandles[Index]);
				const FAnimGenOfflineGeneratorComponentData& Generator(Generators[Index]);

				// Get the full context, so we can get both the current and previous evaluation times.
				const FSequenceInstance& SequenceInstance = EntityLinker->GetInstanceRegistry()->GetInstance(InstanceHandle);
				const FMovieSceneContext& Context = SequenceInstance.GetContext();
				const FFrameTime EvalFrameTime = OptionalEvalTimes
					? OptionalEvalTimes[Index]
					: Context.GetTime();
				const UObject* BoundObject = BoundObjects[Index];

				const float PreviousTimeSeconds = Generator.MapTimeToSectionSeconds(Context.GetPreviousTime(), Context.GetFrameRate());
				const float CurrentTimeSeconds = Generator.MapTimeToSectionSeconds(EvalFrameTime, Context.GetFrameRate());

				// The Task slot for this Generator component is owned exclusively by this entity system. The slot is
				// populated by UAnimGenOfflineGeneratorSection::ImportEntityImpl with an FAnimGenOfflineGeneratorEvalTask.
				TSharedPtr<FAnimGenOfflineGeneratorEvalTask> AnimTask = StaticCastSharedPtr<FAnimGenOfflineGeneratorEvalTask>(EvalTask[Index]);
				if (!BoundObject || !AnimTask.IsValid())
				{
					continue;
				}

				AnimTask->PreviousTime = PreviousTimeSeconds;
				AnimTask->CurrentTime = CurrentTimeSeconds;

				BuildNodeDesc(*AnimTask, NodeDesc[Index]);
			}
		}

		// Publishes the same sampling the evaluation task describes as a node description, which is
		// what the anim op backend consumes. Both are written; the mixer picks one.
		static void BuildNodeDesc(
			const FAnimGenOfflineGeneratorEvalTask& AnimTask,
			UE::MovieScene::FAnimMixerNodeDescPtr& OutNodeDesc)
		{
			using namespace UE::MovieScene;

			UAnimSequence* AnimSequence = AnimTask.ComponentData.AnimSequence;
			if (!AnimSequence)
			{
				OutNodeDesc.Reset();
				return;
			}

			FMovieSceneSequencerPlayerNodeDesc* PlayerDesc = nullptr;

			if (AnimTask.ComponentData.bEvalInPlace)
			{
				FMovieSceneSetRootBoneOpDesc& RootDesc =
					DescReconcile::GetOrCreateSectionDesc<FMovieSceneSetRootBoneOpDesc>(OutNodeDesc);
				RootDesc.RootTransform = FTransform::Identity;
				RootDesc.bRootMotionIsAuthoritative = false;

				PlayerDesc = &DescReconcile::GetOrCreateDesc<FMovieSceneSequencerPlayerNodeDesc>(RootDesc.Input);
			}
			else
			{
				PlayerDesc = &DescReconcile::GetOrCreateSectionDesc<FMovieSceneSequencerPlayerNodeDesc>(OutNodeDesc);
			}

			PlayerDesc->Sequence = AnimSequence;
			PlayerDesc->CurrentTime = AnimTask.CurrentTime;
			PlayerDesc->DeltaTimeRecord.Set(AnimTask.PreviousTime, AnimTask.CurrentTime - AnimTask.PreviousTime);
			PlayerDesc->bIsLooping = false;

			// The generated animation carries no authored notifies for this section to fire.
			PlayerDesc->bFireNotifies = false;
		}
	};
} // namespace UE::AnimGenOffline


UAnimGenOfflineGeneratorEntitySystem::UAnimGenOfflineGeneratorEntitySystem(const FObjectInitializer& ObjInit)
	: Super(ObjInit)
{
	using namespace UE::MovieScene;
	using namespace UE::AnimGenOffline;

	const FAnimGenOfflineGeneratorComponentTypes* AnimGenOfflineComponents = FAnimGenOfflineGeneratorComponentTypes::Get();
	RelevantComponent = AnimGenOfflineComponents->Generator;
	Phase = ESystemPhase::Scheduling;

	if (HasAnyFlags(RF_ClassDefaultObject))
	{
		const FAnimMixerComponentTypes* AnimMixerComponents = FAnimMixerComponentTypes::Get();
		DefineImplicitPrerequisite(UMovieSceneEvalTimeSystem::StaticClass(), GetClass());
		DefineImplicitPrerequisite(UMovieSceneGenericBoundObjectInstantiator::StaticClass(), GetClass());
		DefineImplicitPrerequisite(UMovieSceneBoundSceneComponentInstantiator::StaticClass(), GetClass());
		DefineComponentConsumer(GetClass(), AnimGenOfflineComponents->Generator);
		DefineImplicitPrerequisite(GetClass(), UMovieSceneRestorePreAnimatedStateSystem::StaticClass());
		DefineComponentProducer(GetClass(), AnimMixerComponents->Task);
		DefineComponentProducer(GetClass(), AnimMixerComponents->NodeDesc);
	}
	SystemCategories |= FSystemInterrogator::GetExcludedFromInterrogationCategory();
}

void UAnimGenOfflineGeneratorEntitySystem::OnSchedulePersistentTasks(UE::MovieScene::IEntitySystemScheduler* TaskScheduler)
{
	using namespace UE::MovieScene;
	using namespace UE::AnimGenOffline;

	const FBuiltInComponentTypes* BuiltInComponents = FBuiltInComponentTypes::Get();
	const FAnimMixerComponentTypes* AnimMixerComponents = FAnimMixerComponentTypes::Get();
	const FAnimGenOfflineGeneratorComponentTypes* AnimGenOfflineComponents = FAnimGenOfflineGeneratorComponentTypes::Get();

	FEntityTaskBuilder()
		.Read(BuiltInComponents->InstanceHandle)
		.Read(AnimGenOfflineComponents->Generator)
		.Read(BuiltInComponents->BoundObject)
		.ReadOptional(BuiltInComponents->EvalTime)
		.Write(AnimMixerComponents->Task)
		.Write(AnimMixerComponents->NodeDesc)
		// The Target component is a match filter only, the task never reads its value.
		.FilterAll({AnimMixerComponents->Target})
		.FilterNone({BuiltInComponents->Tags.Ignored})
		.Schedule_PerAllocation<FAnimGenOfflineGeneratorUpdateTask>(&Linker->EntityManager, TaskScheduler, Linker);
}
