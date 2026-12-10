// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OpenColorIOBlueprintLibrary.h"

#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "OpenColorIORendering.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(OpenColorIOBlueprintLibrary)


UOpenColorIOBlueprintLibrary::UOpenColorIOBlueprintLibrary(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{ }


bool UOpenColorIOBlueprintLibrary::ApplyColorSpaceTransform(const UObject* WorldContextObject, const FOpenColorIOColorConversionSettings& ConversionSettings, UTexture* InputTexture, UTextureRenderTarget2D* OutputRenderTarget)
{
	return FOpenColorIORendering::ApplyColorTransform(WorldContextObject->GetWorld(), ConversionSettings, InputTexture, OutputRenderTarget);
}

