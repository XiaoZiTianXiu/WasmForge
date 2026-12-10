// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Factories/AnimSequenceFactory.h"
#include "AnimSequenceConverterFactory.generated.h"

UCLASS(MinimalAPI)
class UAnimSequenceConverterFactory : public UAnimSequenceFactory
{
	GENERATED_BODY()

	// Act just like the regular UAnimSequenceFactory, but with a pre-configured skeleton
	virtual bool ConfigureProperties() override { return true; }
};

