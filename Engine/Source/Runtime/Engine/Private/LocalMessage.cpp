// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GameFramework/LocalMessage.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LocalMessage)

FClientReceiveData::FClientReceiveData()
	: LocalPC(NULL)
	, MessageType(FName("None"))
	, MessageIndex(-1)
	, MessageString(TEXT(""))
	, RelatedPlayerState_1(NULL)
	, RelatedPlayerState_2(NULL)
	, OptionalObject(NULL)
{
	
}

ULocalMessage::ULocalMessage(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

