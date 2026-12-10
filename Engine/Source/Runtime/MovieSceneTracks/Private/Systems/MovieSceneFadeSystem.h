// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "EntitySystem/MovieSceneEntitySystem.h"

#include "MovieSceneFadeSystem.generated.h"

namespace UE::MovieScene
{
	struct FPreAnimatedFadeStateStorage;
}

UCLASS()
class UMovieSceneFadeSystem : public UMovieSceneEntitySystem
{
	GENERATED_BODY()

public:
	UMovieSceneFadeSystem(const FObjectInitializer& ObjInit);

	virtual void OnLink() override;
	virtual void OnSchedulePersistentTasks(UE::MovieScene::IEntitySystemScheduler* TaskScheduler) override;
	virtual void OnRun(FSystemTaskPrerequisites& InPrerequisites, FSystemSubsequentTasks& Subsequents) override;

private:
	TSharedPtr<UE::MovieScene::FPreAnimatedFadeStateStorage> PreAnimatedStorage;
};

