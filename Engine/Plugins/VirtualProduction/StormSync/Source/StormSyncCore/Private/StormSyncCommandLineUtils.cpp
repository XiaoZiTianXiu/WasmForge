// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StormSyncCommandLineUtils.h"

#include "Commandlets/Commandlet.h"

void FStormSyncCommandLineUtils::Parse(const TCHAR* CmdLine, TArray<FName>& Arguments)
{
	TArray<FString> Tokens;
	TArray<FString> Switches;
	TMap<FString, FString> Params;
	UCommandlet::ParseCommandLine(CmdLine, Tokens, Switches, Params);
	
	for (FString Token : Tokens)
	{
		Arguments.Add(FName(*Token));
	}
}
