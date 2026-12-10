// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantUefnModeConsoleVar.h"

#include "HAL/IConsoleManager.h"

namespace UE::AIAssistant
{
	IConsoleVariable* FindUefnModeConsoleVariable()
	{
		return IConsoleManager::Get().FindConsoleVariable(*UefnModeConsoleVariableName);
	}

	bool IsUefnMode()
	{
		auto* UefnModeConsoleVariable = FindUefnModeConsoleVariable();
		return UefnModeConsoleVariable ? UefnModeConsoleVariable->GetBool() : false;
	}

	ScopedUefnModeConsoleVariableRestorer::ScopedUefnModeConsoleVariableRestorer()
	{
		auto* UefnModeConsoleVariable = FindUefnModeConsoleVariable();
		if (UefnModeConsoleVariable)
		{
			bPreviousValue.Emplace(UefnModeConsoleVariable->GetBool());
		}
	}

	ScopedUefnModeConsoleVariableRestorer::~ScopedUefnModeConsoleVariableRestorer()
	{
		if (bPreviousValue.IsSet())
		{
			FindUefnModeConsoleVariable()->Set(bPreviousValue.GetValue());
		}
	}
}