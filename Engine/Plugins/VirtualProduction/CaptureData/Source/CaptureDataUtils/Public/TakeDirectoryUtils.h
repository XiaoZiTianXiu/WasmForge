// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Internationalization/Regex.h"

#define UE_API CAPTUREDATAUTILS_API

namespace UE::CaptureData
{

UE_API FRegexPattern GetRegexPattern();
UE_API bool ExtractInfoFromFileName(const FRegexPattern& InPattern, const FString& InFileName, FString& OutPrefix, FString& OutDigits, FString& OutExtension);

UE_API FString GetFileFormat(const FRegexPattern& InPattern, const FString& InFileName);
UE_API FString GetFileNameFormat(const FString& InDirectory);

UE_API TArray<FString> GetImageSequenceFilesFromPath(const FString& InFullSequencePath, bool bInShouldSort = true);
UE_API bool GetImageDimensionsFromPath(const FString& InImagePath, FIntPoint& OutDimensions);

}

#undef UE_API