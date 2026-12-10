// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Materials/MaterialEnumeration.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MaterialEnumeration)

int32 IMaterialEnumerationProvider::GetValueOrDefault(FName EntryName, int32 DefaultValue) const
{
	int32 Value;
	ResolveValue(EntryName, Value, DefaultValue);
	return Value;
}
