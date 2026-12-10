// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "MyAutoRTFMTestObjectWithSubObjects.generated.h"

UCLASS()
class UMyAutoRTFMTestObjectWithSubObjects : public UObject
{
	GENERATED_BODY()

public:
	static FName GetSubObjectName();

	UMyAutoRTFMTestObjectWithSubObjects(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	UObject* SubObject;

	void DoNothing() const {}
};
