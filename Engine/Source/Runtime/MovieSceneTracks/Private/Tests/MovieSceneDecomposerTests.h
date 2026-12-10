// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

#include "MovieSceneDecomposerTests.generated.h"

UCLASS(MinimalAPI)
class UMovieSceneDecomposerTestObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	float FloatProperty = 0.f;
};

