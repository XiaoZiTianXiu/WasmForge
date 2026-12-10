// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "UObject/ObjectMacros.h"

#include "CommonInputModeTypes.generated.h"

UENUM(BlueprintType)
enum class ECommonInputMode : uint8
{
	Menu	UMETA(Tooltip = "Input is received by the UI only"),
	Game	UMETA(Tooltip = "Input is received by the Game only"),
	All		UMETA(Tooltip = "Input is received by UI and the Game"),

	MAX UMETA(Hidden)
};

inline const TCHAR* LexToString(ECommonInputMode Value)
{
	switch (Value)
	{
	case ECommonInputMode::Menu: return TEXT("Menu"); break;
	case ECommonInputMode::Game: return TEXT("Game"); break;
	case ECommonInputMode::All: return TEXT("All"); break;
	}
	return TEXT("Unknown");
}
