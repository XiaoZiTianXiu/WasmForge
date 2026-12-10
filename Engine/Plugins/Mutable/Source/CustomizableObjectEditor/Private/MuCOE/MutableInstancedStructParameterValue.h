// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "StructUtils/InstancedStruct.h"

#include "MutableInstancedStructParameterValue.generated.h"


/** Host for the details row of any instanced struct parameter.
  *
  * A row needs a named EditAnywhere property to be rooted at, and the parameter value structs cannot serve as
  * that root: their members are VisibleAnywhere, and a child property inherits editability from its owners. The
  * type the picker is allowed to offer is not baked in here, because it varies per parameter and is only known
  * once the Customizable Object is compiled; GenerateInstancedStructValueRow supplies it as instance metadata. */
USTRUCT()
struct FMutableInstancedStructParameterValue
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = MutableInstancedStructParameterValue)
	FInstancedStruct ParameterValue;
};
