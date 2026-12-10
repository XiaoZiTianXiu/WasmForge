// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SPinTypeSelector.h"

#include "PinTypeSelectorFilter.generated.h"

UCLASS(abstract, transient, MinimalAPI, config=Editor)
class UPinTypeSelectorFilter : public UObject
{
	GENERATED_BODY()
public:
	UPROPERTY(config)
	TSoftClassPtr<UPinTypeSelectorFilter> FilterClass = nullptr;

	virtual TSharedPtr<IPinTypeSelectorFilter> GetPinTypeSelectorFilter() const { return TSharedPtr<IPinTypeSelectorFilter>(); }
};