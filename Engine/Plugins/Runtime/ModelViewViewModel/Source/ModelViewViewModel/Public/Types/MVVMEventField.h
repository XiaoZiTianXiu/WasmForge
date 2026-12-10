// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MVVMEventField.generated.h"

/**
 * Generic structure to notify when an event occurs.
 * 
 * class UMyViewmodel : public UMVVMViewModelBase
 * {
 *   UPROPERTY(FieldNotify)
 *   FMVVMEventField SomeEvent;
 *
 *   void OnSomeEvent()
 *   {
 *     UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(SomeEvent);
 *   }
 * };
};
 */
USTRUCT(BlueprintType)
struct FMVVMEventField
{
	GENERATED_BODY()
};
