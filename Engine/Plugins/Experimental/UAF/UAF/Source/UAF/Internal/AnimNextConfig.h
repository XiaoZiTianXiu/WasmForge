// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNextConfig.generated.h"

#define UE_API UAF_API

UCLASS(MinimalAPI, Config=AnimNext)
class UAnimNextConfig : public UObject
{
	GENERATED_BODY()

private:
	// UObject interface
#if WITH_EDITOR
	UE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

public:
	// Gets all allowed asset classes that users can reference that map via GetGraphFromObject
	UFUNCTION()
	static UE_API TArray<UClass*> GetAllowedAssetClasses();
};

#undef UE_API
