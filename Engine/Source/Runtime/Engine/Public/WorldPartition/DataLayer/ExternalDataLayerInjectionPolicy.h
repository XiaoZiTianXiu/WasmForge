// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreFwd.h"
#include "UObject/ObjectMacros.h"

#include "ExternalDataLayerInjectionPolicy.generated.h"

#define UE_API ENGINE_API

class UWorld;
class UExternalDataLayerAsset;

UCLASS(MinimalAPI)
class UExternalDataLayerInjectionPolicy : public UObject
{
	GENERATED_BODY()

#if WITH_EDITOR
public:
	UE_API virtual bool CanInject(const UWorld* InWorld, const UExternalDataLayerAsset* InExternalDataLayerAsset, const UObject* InClient, FText* OutFailureReason = nullptr) const;
#endif
};

#undef UE_API
