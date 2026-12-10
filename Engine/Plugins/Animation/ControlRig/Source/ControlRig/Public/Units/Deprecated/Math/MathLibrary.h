// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace FRigMathLibrary
{
	template<typename Type>
	Type Multiply(const Type Argument0, const Type Argument1)
	{
		return Argument0 * Argument1;
	}

	template<typename Type>
	Type Add(const Type Argument0, const Type Argument1)
	{
		return Argument0 + Argument1;
	}

	template<typename Type>
	Type Subtract(const Type Argument0, const Type Argument1)
	{
		return Argument0 - Argument1;
	}

	template<typename Type>
	Type Divide(const Type Argument0, const Type Argument1)
	{
		return Argument0 / Argument1;
	}
};
