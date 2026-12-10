// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassMovementTypes.h"
#include "HAL/IConsoleManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MassMovementTypes)

namespace UE::Mass::ProcessorGroupNames
{
	const FName SpringMovement = TEXT("SpringMovement");
}

namespace UE::MassMovement
{
	int32 bFreezeMovement = 0;
	FAutoConsoleVariableRef CVarFreezeMovement(TEXT("mass.debug.FreezeMovement"), bFreezeMovement, TEXT("Freeze any movement by common movement processors."));

} // UE::MassMovement
