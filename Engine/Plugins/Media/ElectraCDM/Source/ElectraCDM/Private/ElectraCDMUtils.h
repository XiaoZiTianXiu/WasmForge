// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <CoreMinimal.h>

namespace ElectraCDMUtils
{
	FString Base64UrlEncode(const TArray<uint8>& InData);
	bool Base64UrlDecode(TArray<uint8>& OutData, FString InString);
	FString StripDashesFromKID(const FString& InKID);
	void ConvertKIDToBin(TArray<uint8>& OutBinKID, const FString& InKID);
	FString ConvertKIDToBase64(const FString& InKID);
	void StringToArray(TArray<uint8>& OutArray, const FString& InString);
	FString ArrayToString(const TArray<uint8>& InArray, int32 InStartAt=0);
}
