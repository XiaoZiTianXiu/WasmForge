// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RemoteControlPresetActor.h"

ARemoteControlPresetActor::ARemoteControlPresetActor()
{
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("RootComponent0"));
	check(RootComponent);

#if WITH_EDITOR
	RootComponent->bVisualizeComponent = true;
#endif // WITH_EDITOR

	RootComponent->SetMobility(EComponentMobility::Static);

	SetHidden(true);
	SetCanBeDamaged(false);
}
