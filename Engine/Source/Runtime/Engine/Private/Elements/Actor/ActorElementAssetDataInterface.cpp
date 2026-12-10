// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Elements/Actor/ActorElementAssetDataInterface.h"

#include "Elements/Actor/ActorElementData.h"
#include "GameFramework/Actor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ActorElementAssetDataInterface)

FAssetData UActorElementAssetDataInterface::GetAssetData(const FTypedElementHandle& InElementHandle)
{
	AActor* RawActorPtr = ActorElementDataUtil::GetActorFromHandle(InElementHandle);
	return FAssetData(RawActorPtr);
}

