// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMFunctions/RigVMFunction_ConsoleVariable.h"

#include "HAL/IConsoleManager.h"
#include "RigVMCore/RigVMExecuteContext.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMFunction_ConsoleVariable)

const IConsoleVariable* FRigVMFunction_GetConsoleVariableBase::FindConsoleVariable(const FRigVMExecuteContext& InExecuteContext, const FName InName, FRigVMFunction_GetConsoleVariableWorkData& InOutWorkData)
{
	if (InOutWorkData.Variable != nullptr && InOutWorkData.CachedName == InName)
	{
		return InOutWorkData.Variable;
	}

	if (InName.IsNone())
	{
		return nullptr;
	}

	InOutWorkData.CachedName = InName;
	InOutWorkData.Variable = IConsoleManager::Get().FindConsoleVariable(*InName.ToString());
	if (InOutWorkData.Variable == nullptr)
	{
		static constexpr TCHAR MissingConsoleVariableFormat[] = TEXT("Console variable '%s' could not be found.");
		InExecuteContext.Logf(EMessageSeverity::Error, MissingConsoleVariableFormat, *InName.ToString());
	}

	return InOutWorkData.Variable;
}

FRigVMFunction_GetConsoleVariableBool_Execute()
{
	Value = false;

	if (const IConsoleVariable* Variable = FindConsoleVariable(ExecuteContext, Name, WorkData))
	{
		Value = Variable->GetBool();
	}
}

FRigVMFunction_GetConsoleVariableInt_Execute()
{
	Value = 0;

	if (const IConsoleVariable* Variable = FindConsoleVariable(ExecuteContext, Name, WorkData))
	{
		Value = Variable->GetInt();
	}
}

FRigVMFunction_GetConsoleVariableFloat_Execute()
{
	Value = 0.f;

	if (const IConsoleVariable* Variable = FindConsoleVariable(ExecuteContext, Name, WorkData))
	{
		Value = Variable->GetFloat();
	}
}

FRigVMFunction_GetConsoleVariableString_Execute()
{
	Value.Reset();

	if (const IConsoleVariable* Variable = FindConsoleVariable(ExecuteContext, Name, WorkData))
	{
		Value = Variable->GetString();
	}
}
