// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AsyncActionGetStreamers.h"

void UAsyncAction_GetStreamers::Activate()
{
	SignallingConnectionComponent->AsyncRequestStreamerList([this](const TArray<FString>& StreamerList) {
		Completed.Broadcast(StreamerList);
		SetReadyToDestroy();
	});
}

UAsyncAction_GetStreamers* UAsyncAction_GetStreamers::GetStreamerIdList(UPixelStreamingSignallingComponent* SignallingComponent)
{
	UAsyncAction_GetStreamers* Action = NewObject<UAsyncAction_GetStreamers>();
	Action->SignallingConnectionComponent = SignallingComponent;
	Action->RegisterWithGameInstance(SignallingComponent);
	return Action;
}
