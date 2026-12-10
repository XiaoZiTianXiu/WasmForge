// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_TESTS

#include "UObject/Object.h"

#include "ClassDefaultObjectTest.generated.h"

UCLASS()
class UClassDefaultObjectTest : public UObject
{
	GENERATED_BODY()

public:
	int32 NumPostInitProperties = 0;

	// PostInitProperties is called before RF_NeedInitialization is removed
	// so its a good place to modify a non-atomic value to see if there is 
	// any race during default object construction.
	virtual void PostInitProperties()
	{
		Super::PostInitProperties();

		NumPostInitProperties++;
	}
};

#endif