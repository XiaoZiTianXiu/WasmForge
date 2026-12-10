// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Commands/BaseCommand.h"

PRAGMA_DISABLE_DEPRECATION_WARNINGS
FBaseCommandArgs::FBaseCommandArgs(const FString& InCommandName)
	: CommandName(InCommandName)
{
}

const FString& FBaseCommandArgs::GetCommandName() const
{
	return CommandName;
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS