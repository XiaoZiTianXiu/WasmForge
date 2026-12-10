// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

class UAvaBroadcast;

struct FAvaBroadcastSerialization
{
	static bool SaveBroadcastToJson(const UAvaBroadcast* InBroadcast, const FString& InFilename);
	static bool LoadBroadcastFromJson(const FString& InFilename, UAvaBroadcast* OutBroadcast);

	static bool SaveBroadcastToXml(UAvaBroadcast* InBroadcast, const FString& InFilename);
	static bool LoadBroadcastFromXml(const FString& InFilename, UAvaBroadcast* OutBroadcast);
};