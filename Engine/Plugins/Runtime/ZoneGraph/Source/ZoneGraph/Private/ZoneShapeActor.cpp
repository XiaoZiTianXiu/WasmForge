// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ZoneShapeActor.h"
#include "UObject/ConstructorHelpers.h"
#include "ZoneShapeComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ZoneShapeActor)

AZoneShape::AZoneShape(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	ShapeComponent = CreateDefaultSubobject<UZoneShapeComponent>(TEXT("ShapeComp"));

	RootComponent = ShapeComponent;

	SetHidden(true);
	SetCanBeDamaged(false);

#if WITH_EDITORONLY_DATA
	bIsSpatiallyLoaded = false;
#endif
}
