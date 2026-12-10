// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

//~=============================================================================
// TextureExporterTGA
//~=============================================================================

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Exporters/Exporter.h"
#include "Exporters/TextureExporterGeneric.h"
#include "TextureExporterTGA.generated.h"

UCLASS(MinimalAPI)
class UTextureExporterTGA : public UTextureExporterGeneric
{
	GENERATED_UCLASS_BODY()
	
	UNREALED_API virtual bool SupportsTexture(UTexture* Texture) const override;
};
