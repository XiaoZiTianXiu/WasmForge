// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StormSyncAvaBridgeUtils.h"
#include "Broadcast/AvaBroadcast.h"

TArray<FString> FStormSyncAvaBridgeUtils::GetServerNamesForChannel(const FString& InChannelName)
{
	TArray<FString> ServerNames;

	if (UAvaBroadcast* Broadcast = UAvaBroadcast::GetBroadcast())
	{
		const FAvaBroadcastOutputChannel Channel = Broadcast->GetCurrentProfile().GetChannel(FName(*InChannelName));
		if (Channel.IsValidChannel())
		{
			TArray<UMediaOutput*> Outputs = Channel.GetMediaOutputs();
			for (const UMediaOutput* Output : Outputs)
			{
				FAvaBroadcastMediaOutputInfo OutputInfo = Channel.GetMediaOutputInfo(Output);
				if (OutputInfo.IsValid() && OutputInfo.IsRemote())
				{
					ServerNames.Add(OutputInfo.ServerName);
				}
			}
		}
	}

	return ServerNames;
}
