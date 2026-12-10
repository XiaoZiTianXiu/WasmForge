// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UniversalObjectLocatorParameterTypeHandle.h"
#include "UniversalObjectLocatorRegistry.h"

namespace UE::UniversalObjectLocator
{


UScriptStruct* FParameterTypeHandle::Resolve(UScriptStruct* Expected) const
{
	if (Handle == 0xff)
	{
		return nullptr;
	}

	UScriptStruct* Result = FRegistry::Get().ParameterTypes[Handle];
	check(!Expected || Result == Expected);
	return Result;
}


} // namespace UE::UniversalObjectLocator