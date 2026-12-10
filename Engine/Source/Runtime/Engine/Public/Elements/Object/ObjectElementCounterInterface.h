// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Framework/TypedElementCounter.h"
#include "ObjectElementCounterInterface.generated.h"

UCLASS(MinimalAPI)
class UObjectElementCounterInterface : public UObject, public ITypedElementCounterInterface
{
	GENERATED_BODY()

public:
	ENGINE_API virtual void IncrementCountersForElement(const FTypedElementHandle& InElementHandle, FTypedElementCounter& InOutCounter) override;
	ENGINE_API virtual void DecrementCountersForElement(const FTypedElementHandle& InElementHandle, FTypedElementCounter& InOutCounter) override;

	static ENGINE_API void IncrementCounterForObjectClass(const UObject* InObject, FTypedElementCounter& InOutCounter);
	static ENGINE_API void DecrementCounterForObjectClass(const UObject* InObject, FTypedElementCounter& InOutCounter);
};
