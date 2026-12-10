// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WaterBrushActorInterface.h"
#include "Components/PrimitiveComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(WaterBrushActorInterface)

UWaterBrushActorInterface::UWaterBrushActorInterface(const FObjectInitializer& ObjectInitializer)
: Super(ObjectInitializer)
{
}

#if WITH_EDITOR
TArray<UPrimitiveComponent*> IWaterBrushActorInterface::GetBrushRenderableComponents() const
{
	return TArray<UPrimitiveComponent*>();
}

IWaterBrushActorInterface::FWaterBrushActorChangedEvent& IWaterBrushActorInterface::GetOnWaterBrushActorChangedEvent()
{
	static IWaterBrushActorInterface::FWaterBrushActorChangedEvent WaterBrushActorChangedEvent;
	return WaterBrushActorChangedEvent;
}

#endif //WITH_EDITOR



