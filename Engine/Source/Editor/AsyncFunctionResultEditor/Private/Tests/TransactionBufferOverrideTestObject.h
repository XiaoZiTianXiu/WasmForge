// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"

#include "TransactionBufferOverrideTestObject.generated.h"

/** Transactional object the transaction buffer override specs edit and Modify(). */
UCLASS(Hidden, Transient)
class UTransactionBufferOverrideTestObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	float Value = 0.0f;
};
