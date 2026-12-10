// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantProjectIdConsoleVar.h"

#include "HAL/IConsoleManager.h"

namespace UE::AIAssistant
{
	IConsoleVariable* FindProjectIdConsoleVariable()
	{
		return IConsoleManager::Get().FindConsoleVariable(*ProjectIdConsoleVariableName);
	}

	ScopedProjectIdConsoleVariableRestorer::ScopedProjectIdConsoleVariableRestorer()
	{
		IConsoleVariable* ProjectIdConsoleVariable = FindProjectIdConsoleVariable();
		if (ProjectIdConsoleVariable)
		{
			PreviousValue.Emplace(ProjectIdConsoleVariable->GetString());
		}
	}

	ScopedProjectIdConsoleVariableRestorer::~ScopedProjectIdConsoleVariableRestorer()
	{
		if (PreviousValue.IsSet())
		{
			FindProjectIdConsoleVariable()->Set(*PreviousValue.GetValue());
		}
	}
}
