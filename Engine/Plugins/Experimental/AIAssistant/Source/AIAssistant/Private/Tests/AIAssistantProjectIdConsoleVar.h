// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/UnrealString.h"
#include "Misc/Optional.h"

#include "AIAssistantConsole.h"

class IConsoleVariable;

namespace UE::AIAssistant
{
	// Find the console variable that carries the host's project identifier. Returns
	// nullptr when the AIAssistant module has not registered it.
	IConsoleVariable* FindProjectIdConsoleVariable();

	// Saves the project id console variable on construction and restores it on destruction.
	// A no-op when the console variable is not registered.
	class ScopedProjectIdConsoleVariableRestorer
	{
	public:
		ScopedProjectIdConsoleVariableRestorer();
		~ScopedProjectIdConsoleVariableRestorer();

	private:
		TOptional<FString> PreviousValue;
	};
}
