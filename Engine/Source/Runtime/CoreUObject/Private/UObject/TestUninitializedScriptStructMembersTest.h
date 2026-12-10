// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/ObjectPtr.h"

#include "TestUninitializedScriptStructMembersTest.generated.h"

class UObject;

// Helper struct to test if member initialization tests work properly
USTRUCT()
struct FTestUninitializedScriptStructMembersTest
{
    GENERATED_BODY()

	UPROPERTY(Transient)
	TObjectPtr<UObject> UninitializedObjectReference{NoInit};

	UPROPERTY(Transient)
	TObjectPtr<UObject> InitializedObjectReference = nullptr;

	UPROPERTY(Transient)
	float UnusedValue;
};
