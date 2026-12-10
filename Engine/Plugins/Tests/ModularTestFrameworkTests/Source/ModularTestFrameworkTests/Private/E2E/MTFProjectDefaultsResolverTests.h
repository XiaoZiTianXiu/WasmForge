// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ModularSpec.h"

#include "MTFProjectDefaultsResolverTests.generated.h"

UCLASS()
class UMTFProjectDefaultsResolverSpec : public UModularSpec
{
	GENERATED_BODY()

public:
	virtual void Define() override;
};
