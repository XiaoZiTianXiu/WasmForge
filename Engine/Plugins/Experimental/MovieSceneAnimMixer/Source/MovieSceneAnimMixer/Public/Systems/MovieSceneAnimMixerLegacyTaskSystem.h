// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimMixerComponentTypes.h"
#include "CoreTypes.h"
#include "EntitySystem/MovieSceneEntitySystem.h"

#include "MovieSceneAnimMixerLegacyTaskSystem.generated.h"

struct FAnimNextEvaluationTask;

namespace UE::MovieScene
{
	/**
	 * Derives a node description from an evaluation task, so a section written before anim nodes
	 * still contributes to the mixer.
	 *
	 * Reuses OutNodeDesc when it already wraps LegacyTask, because the description's address has to
	 * stay put for a live node reading through it, and rebuilding would discard that node's state.
	 */
	MOVIESCENEANIMMIXER_API void UpgradeLegacyTaskToNodeDesc(
		const TSharedPtr<FAnimNextEvaluationTask>& LegacyTask,
		FAnimMixerNodeDescPtr& OutNodeDesc);
}

/**
 * Fills in the node description for entities that only carry an evaluation task.
 *
 * Runs before the mixer so a legacy section is indistinguishable from one that authored a
 * description itself by the time the mixer gathers its entries.
 */
UCLASS(MinimalAPI)
class UMovieSceneAnimMixerLegacyTaskSystem : public UMovieSceneEntitySystem
{
public:

	GENERATED_BODY()

	UMovieSceneAnimMixerLegacyTaskSystem(const FObjectInitializer& ObjInit);

private:

	virtual void OnSchedulePersistentTasks(UE::MovieScene::IEntitySystemScheduler* TaskScheduler) override;
};
