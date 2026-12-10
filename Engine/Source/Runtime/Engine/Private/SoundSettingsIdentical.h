// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Class.h"
#include "UObject/UnrealType.h"

namespace UE::Audio::Private
{
	// Compares every saved property of a settings struct, so a new field is always included. Loops the properties itself
	// rather than calling CompareScriptStruct, which would come back to the struct's own Identical.
	inline bool AreSavedPropertiesIdentical(const UScriptStruct& Struct, const void* A, const void* B, uint32 PortFlags)
	{
		for (TFieldIterator<FProperty> It(&Struct); It; ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_Deprecated | CPF_Transient))
			{
				continue;
			}

			for (int32 Index = 0; Index < It->ArrayDim; ++Index)
			{
				if (!It->Identical_InContainer(A, B, Index, PortFlags))
				{
					return false;
				}
			}
		}
		return true;
	}
}
