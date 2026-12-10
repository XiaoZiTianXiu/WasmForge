// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Interface.h"
#include "ICompositingTextureLookupTable.generated.h"

class UTexture;

UINTERFACE(MinimalAPI, BlueprintType, meta = (CannotImplementInterfaceInBlueprint))
class UCompositingTextureLookupTable : public UInterface
{
	GENERATED_UINTERFACE_BODY()
};

class COMPOSURE_API ICompositingTextureLookupTable
{
	GENERATED_IINTERFACE_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Composure")
	virtual bool FindNamedPassResult(FName LookupName, UTexture*& OutTexture) const = 0;
};
