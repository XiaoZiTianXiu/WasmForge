// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "UObject/ObjectKey.h"
#include "EntitySystem/MovieSceneEntitySystem.h"
#include "EvaluationVM/EvaluationTask.h"
#include "MovieSceneAnimBusSystem.generated.h"

class UMovieSceneAnimMixerSystem;
struct FMovieSceneAnimBusData;

// Evaluation task that pushes the pose a named bus holds onto the VM's keyframe stack. Used by
// UMovieSceneAnimBusSection to inject poses written by bus-target mixers into a consuming mixer's
// program.
USTRUCT()
struct MOVIESCENEANIMMIXER_API FMovieSceneAnimBusReadTask : public FAnimNextEvaluationTask
{
	GENERATED_BODY()

	DECLARE_ANIM_EVALUATION_TASK(FMovieSceneAnimBusReadTask)

	static FMovieSceneAnimBusReadTask Make(FName InBusName, FObjectKey InBoundObjectKey, UMovieSceneAnimMixerSystem* InMixerSystem);

	virtual void Execute(UE::UAF::FEvaluationVM& VM) const override;

	UPROPERTY()
	FName BusName;

	FObjectKey BoundObjectKey;

	TWeakObjectPtr<UMovieSceneAnimMixerSystem> MixerSystem;

	/**
	 * What the bus held when the program this task belongs to was built. Filled in by the mixer as it
	 * copies the task into the program, so executing never reads the mixer system from a worker.
	 */
	TSharedPtr<FMovieSceneAnimBusData> BusData;
};

// System that creates/updates FMovieSceneAnimBusReadTask instances on entities
// with BusName components. Runs before UMovieSceneAnimMixerSystem so bus read
// tasks are in place before the mixer builds its evaluation program.
UCLASS(MinimalAPI)
class UMovieSceneAnimBusSystem : public UMovieSceneEntitySystem
{
public:

	GENERATED_BODY()

	UMovieSceneAnimBusSystem(const FObjectInitializer& ObjInit);

private:

	virtual void OnSchedulePersistentTasks(UE::MovieScene::IEntitySystemScheduler* TaskScheduler) override;
};
