// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugViewTestActor.h"

#include "Components/SceneComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LiveDebugViewTestActor)

int32 ALiveDebugViewTestActor::CountedValueCalls = 0;

ALiveDebugViewTestActor::ALiveDebugViewTestActor()
{
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("TestRoot"));
	PrimaryActorTick.bCanEverTick = false;
}

int32 ALiveDebugViewTestActor::GetCountedValue() const
{
	++CountedValueCalls;
	return 1;
}
