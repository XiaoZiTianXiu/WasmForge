// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"
#include "CinematicLevelViewportToolbarContext.generated.h"

class SCinematicLevelViewport;

UCLASS()
class UCinematicLevelViewportToolbarContext : public UObject
{
	GENERATED_BODY()

public:
	TWeakPtr<SCinematicLevelViewport> CinematicLevelViewport;
};
