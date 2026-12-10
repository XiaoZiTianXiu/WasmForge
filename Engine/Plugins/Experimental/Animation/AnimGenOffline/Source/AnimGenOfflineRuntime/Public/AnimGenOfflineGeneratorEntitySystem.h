// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EntitySystem/MovieSceneEntitySystem.h"
#include "AnimGenOfflineGeneratorEntitySystem.generated.h"


UCLASS(MinimalAPI)
class UAnimGenOfflineGeneratorEntitySystem
	: public UMovieSceneEntitySystem
{
	GENERATED_BODY()

public:
	explicit UAnimGenOfflineGeneratorEntitySystem(const FObjectInitializer& ObjInit);

private:
	virtual void OnSchedulePersistentTasks(UE::MovieScene::IEntitySystemScheduler* TaskScheduler) override;
};
