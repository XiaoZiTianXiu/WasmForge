// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CommandHandler.h"
#include "Commands/BaseCommand.h"

PRAGMA_DISABLE_DEPRECATION_WARNINGS
bool FCommandHandler::Execute(TSharedPtr<FBaseCommandArgs> InCommandArgs)
{
	if (FExecutor* Executor = Executors.Find(InCommandArgs->GetCommandName()); Executor)
	{
		if (Executor->IsBound())
		{
			return Executor->Execute(MoveTemp(InCommandArgs));
		}
	}

	return false;
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

TArray<FString> FCommandHandler::GetCommands() const
{
	TArray<FString> Commands;
	Executors.GetKeys(Commands);

	return Commands;
}

void FCommandHandler::RegisterCommand(const FString& InCommandName, FExecutor InExecutor)
{
	if (!Executors.Contains(InCommandName))
	{
		Executors.Emplace(InCommandName, MoveTemp(InExecutor));
	}
}