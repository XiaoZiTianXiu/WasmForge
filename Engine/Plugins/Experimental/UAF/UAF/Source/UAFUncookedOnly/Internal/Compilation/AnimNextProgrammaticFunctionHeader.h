// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Param/ParamType.h"
#include "StructUtils/PropertyBag.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"

/**
 * Struct wrapping a RigVM Function header. Also contains some metadata used to drive compilation.
 */
struct FAnimNextProgrammaticFunctionHeader
{
	/** RigVM Function Header we are wrapping */
	FRigVMGraphFunctionHeader FunctionHeader;

	/** Whether or not this function header represents a public (or private) function */
	bool bIsPublic = true;

	bool operator==(const FAnimNextProgrammaticFunctionHeader& Other) const = default;
};

