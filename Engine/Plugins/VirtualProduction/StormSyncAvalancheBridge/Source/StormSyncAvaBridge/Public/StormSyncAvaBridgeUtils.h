// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "Containers/StringFwd.h"

class STORMSYNCAVABRIDGE_API FStormSyncAvaBridgeUtils
{
public:
	/** Returns the list of Ava Playback Server nmes for a given channel */
	static TArray<FString> GetServerNamesForChannel(const FString& InChannelName);
};
