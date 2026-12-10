// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

struct FLiveCodingManifest
{
	FString LinkerPath;
	TMap<FString, FString> LinkerEnvironment;
	TMap<FString, TArray<FString>> BinaryToObjectFiles;
	TMap<FString, TArray<FString>> Libraries;
	TArray<TPair<FString, FString>> VfsEntries;

	bool Read(const TCHAR* FileName, FString& OutFailReason);
	bool Parse(FJsonObject& Object, FString& OutFailReason);
};
