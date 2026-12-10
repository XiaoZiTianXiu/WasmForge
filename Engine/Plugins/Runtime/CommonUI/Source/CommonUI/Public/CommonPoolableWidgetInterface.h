// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "CommonPoolableWidgetInterface.generated.h"

#define UE_API COMMONUI_API

UINTERFACE(MinimalAPI)
class UCommonPoolableWidgetInterface : public UInterface
{
	GENERATED_BODY()
};

/**
 * Widget pool, if implemented WidgetFactory will attempt to reuse implementing widget objects.
 */
class ICommonPoolableWidgetInterface
{
	GENERATED_BODY()

protected:
	UFUNCTION(BlueprintNativeEvent, Category = "Common Poolable Widget")
	UE_API void OnAcquireFromPool();

	UFUNCTION(BlueprintNativeEvent, Category = "Common Poolable Widget")
	UE_API void OnReleaseToPool();
};

#undef UE_API
