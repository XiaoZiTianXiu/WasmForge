// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "ConsoleVariable.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/KismetSystemLibrary.h"
#include "UserToolBoxBasicCommand.h"
void UConsoleVariable::Execute()
{
	
	for (const FString& Command : ConsoleCommands)
	{
		UE_LOGF(LogUserToolBoxBasicCommand, Log, "Executing Console Command \"%ls\" .", *Command);
		UKismetSystemLibrary::ExecuteConsoleCommand(GetWorld(), Command, nullptr);
	}
	
}
