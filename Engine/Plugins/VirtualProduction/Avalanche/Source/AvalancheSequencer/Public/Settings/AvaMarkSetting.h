// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Marks/AvaMark.h"
#include "MovieSceneMarkedFrame.h"
#include "AvaMarkSetting.generated.h"

USTRUCT()
struct FAvaMarkSetting
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Mark")
	FString Label;

	UPROPERTY(EditAnywhere, Category = "Mark")
	int32 FrameNumber = 0;

	UPROPERTY(EditAnywhere, Category = "Mark")
	FAvaMark Mark;
};
