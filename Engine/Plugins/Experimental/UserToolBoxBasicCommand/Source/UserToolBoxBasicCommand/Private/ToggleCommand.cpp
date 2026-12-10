// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "ToggleCommand.h"
#include "Engine/Selection.h"
void UToggleCommand::Execute()
{
	if (Commands.IsEmpty())
	{
		return;
	}
	if (CurrentIndex>=Commands.Num())
	{
		CurrentIndex=0;
	}
	UUTBBaseCommand* Current=Commands[CurrentIndex];
	CurrentIndex++;
	if (!IsValid(Current))
	{
		return;
	}
	Current->ExecuteCommand();
}
