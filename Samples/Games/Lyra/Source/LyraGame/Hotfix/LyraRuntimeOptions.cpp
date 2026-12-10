// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LyraRuntimeOptions.h"

#include "UObject/Class.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LyraRuntimeOptions)

ULyraRuntimeOptions::ULyraRuntimeOptions()
{
	OptionCommandPrefix = TEXT("ro");
}

ULyraRuntimeOptions* ULyraRuntimeOptions::GetRuntimeOptions()
{
	return GetMutableDefault<ULyraRuntimeOptions>();
}

const ULyraRuntimeOptions& ULyraRuntimeOptions::Get()
{
	const ULyraRuntimeOptions& RuntimeOptions = *GetDefault<ULyraRuntimeOptions>();
	return RuntimeOptions;
}
