// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WidgetStyleDataArray.generated.h"

class UWidgetStyleData;

USTRUCT()
struct VCAMEXTENSIONS_API FWidgetStyleDataArray
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere, Instanced, Category = "Virtual Camera")
	TArray<TObjectPtr<UWidgetStyleData>> Styles;
};