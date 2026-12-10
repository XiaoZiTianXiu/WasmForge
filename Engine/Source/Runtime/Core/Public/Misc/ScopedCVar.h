// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/UnrealString.h"
#include "HAL/IConsoleManager.h"
#include "UObject/NameTypes.h"

/**
* FScopedCVar Allows a CVar to be temporarily set to a particular value.
* Nested scopes still get popped off correctly since ECVF_SetByTemp is
* an array type.
*/

template<typename T>
class FScopedCVar
{
public:
	FScopedCVar(FString InConsoleVariableName, T Value, FName Tag = "FScopedCVar")
		: CachedVariableName(InConsoleVariableName)
		, CachedTag(Tag)
	{
		IConsoleVariable* ConsoleVariable = IConsoleManager::Get().FindConsoleVariable(*CachedVariableName);
		if (ensure(ConsoleVariable))
		{
			ConsoleVariable->Set(Value, ECVF_SetByTemp, Tag);
		}
	}

	~FScopedCVar()
	{
		IConsoleVariable* ConsoleVariable = IConsoleManager::Get().FindConsoleVariable(*CachedVariableName);
		if (ensure(ConsoleVariable))
		{
			ConsoleVariable->Unset(ECVF_SetByTemp, CachedTag);
		}
	}

	FScopedCVar(const FScopedCVar&) = delete;
	FScopedCVar& operator=(const FScopedCVar&) = delete;

private:
	FString CachedVariableName;
	FName CachedTag;
};
