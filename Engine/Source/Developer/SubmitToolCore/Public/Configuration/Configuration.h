// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FConfiguration
{
public:
	static void Init();
	static FString Substitute(const FString& InStr);
	static FString SubstituteAndNormalizeFilename(const FString& InStr);
	static FString SubstituteAndNormalizeDirectory(const FString& InStr);
	static void AddOrUpdateEntry(const FString& Key, const FString& NewValue);

private:
	static FString GetLastSyncedCLFromUGS(const FString& InRootDir);
	static TSharedPtr<FConfiguration> Instance;
	TMap<FString, FString> Values;
};