// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PrimitiveSphere.generated.h"


USTRUCT(DisplayName = "Sphere")
struct FPrimitiveSphere
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Primitive)
	FSphere3d Sphere;
};