// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ConcertInheritableClassOption.generated.h"

/** Base struct for settings intended for classes */
USTRUCT()
struct FConcertInheritableClassOption
{
	GENERATED_BODY()

	/** Whether to inherit the settings from the base class. */
	UPROPERTY(EditAnywhere, Category = "Config")
	bool bInheritFromBase = true;
};
