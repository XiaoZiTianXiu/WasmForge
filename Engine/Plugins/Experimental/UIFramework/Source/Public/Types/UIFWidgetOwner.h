// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


#include "UIFWidgetOwner.generated.h"

class UGameInstance;
class APlayerController;
class UWorld;

/**
 *
 */
USTRUCT()
struct FUIFrameworkWidgetOwner
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<APlayerController> PlayerController = nullptr;

	UPROPERTY()
	TObjectPtr<UGameInstance> GameInstance = nullptr;

	UPROPERTY()
	TObjectPtr<UWorld> World = nullptr;
};
