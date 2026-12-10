// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2E/MTFInvokeArgs.h"

#include "ModularTestLog.h"
#include "Misc/OutputDeviceNull.h"
#include "UObject/Class.h"

FInstancedStruct UMTFInvokeArgs::MakeInstancedStructFromText(UScriptStruct* ScriptStruct, const FString& Text)
{
	FInstancedStruct Result;
	if (ScriptStruct == nullptr)
	{
		return Result;
	}

	Result.InitializeAs(ScriptStruct, nullptr);

	FOutputDeviceNull NullError;
	const TCHAR* ParseEnd = ScriptStruct->ImportText(*Text, Result.GetMutableMemory(), nullptr, PPF_None, &NullError, ScriptStruct->GetName());
	if (ParseEnd == nullptr)
	{
		UE_LOGF(LogModularTest, Warning, "MakeInstancedStructFromText: ImportText failed for '%ls' (script-author input parse error)", *ScriptStruct->GetName());
		Result.Reset();
	}

	return Result;
}

FString UMTFInvokeArgs::InstancedStructToText(const FInstancedStruct& Value)
{
	if (!Value.IsValid())
	{
		return FString();
	}

	FString Text;
	Value.GetScriptStruct()->ExportText(Text, Value.GetMemory(), Value.GetMemory(), nullptr, PPF_None, nullptr);
	return Text;
}
