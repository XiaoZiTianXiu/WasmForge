// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ImagePlate.h"
#include "ImagePlateComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ImagePlate)

AImagePlate::AImagePlate(const FObjectInitializer& Init)
	: Super(Init)
{
	ImagePlate = Init.CreateDefaultSubobject<UImagePlateComponent>(this, "ImagePlateComponent");
	RootComponent = ImagePlate;
}
