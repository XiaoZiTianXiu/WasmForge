// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Framework/Ticker/AvaTickerActor.h"
#include "Framework/Ticker/AvaTickerComponent.h"

AAvaTickerActor::AAvaTickerActor()
{
	TickerComponent = CreateDefaultSubobject<UAvaTickerComponent>(TEXT("TickerComponent"));
}

#if WITH_EDITOR
FString AAvaTickerActor::GetDefaultActorLabel() const
{
	return TEXT("Motion Design Ticker Actor");
}
#endif
