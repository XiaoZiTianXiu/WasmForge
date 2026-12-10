// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GeometryCacheAbcFileActor.h"
#include "GeometryCacheAbcFileComponent.h"

AGeometryCacheAbcFileActor::AGeometryCacheAbcFileActor(const FObjectInitializer& ObjectInitializer)
: Super(ObjectInitializer)
{
	GeometryCacheAbcFileComponent = CreateDefaultSubobject<UGeometryCacheAbcFileComponent>(TEXT("GeometryCacheAbcFileComponent"));
	RootComponent = GeometryCacheAbcFileComponent;
}
