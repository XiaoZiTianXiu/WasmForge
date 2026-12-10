// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

struct FSdpMediaTrack;
struct FSdpSession;

class FSdpParser
{
public:
	static TUniquePtr<FSdpSession> Parse(const FString& InSdpBody, const FString& InContentBaseUrl);

private:
	static bool ParseMediaLine(const FString& InMediaLine, FSdpMediaTrack& OutMediaTrack);
	static bool ParseAttributeLine(const FString& InAttributeLine, FSdpMediaTrack& InMediaTrack);
	static bool ParseRtpMap(const FString& InRtpMap, FSdpMediaTrack& InTrack);
	static bool ParseFormatParameters(const FString& InFormatParameters, FSdpMediaTrack& InTrack);
	static bool ParseH264StreamPropertyParameterSets(const FString& InH264StreamPropertyParameterSets, FSdpMediaTrack& InTrack);

	static bool Base64Decode(const FString& InBase64EncodedString, TArray<uint8>& OutBuffer);
	static bool HexDecode(const FString& InHexEncodedString, TArray<uint8>& OutBuffer);
};
