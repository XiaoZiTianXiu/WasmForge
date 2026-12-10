// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Nodes/Framing/CameraFramingZone.h"
#include "Systems/MovieScenePropertySystem.h"

#include "MovieSceneCameraFramingZonePropertySystem.generated.h"

Expose_TNameOf(FCameraFramingZone);

UCLASS(MinimalAPI)
class UMovieSceneCameraFramingZonePropertySystem : public UMovieScenePropertySystem
{
public:

	GENERATED_BODY()
	
	UMovieSceneCameraFramingZonePropertySystem(const FObjectInitializer& ObjInit);

	virtual void OnRun(FSystemTaskPrerequisites& InPrerequisites, FSystemSubsequentTasks& Subsequents) override;
};

