// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

//=============================================================================
// TextureExporterDDS
//=============================================================================

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Exporters/Exporter.h"
#include "Exporters/TextureExporterGeneric.h"
#include "Engine/Texture.h"
#include "TextureExporterDDS.generated.h"

UCLASS()
class UTextureExporterDDS : public UTextureExporterGeneric
{
	GENERATED_UCLASS_BODY()

	virtual bool SupportsObject(UObject* Object) const override;

	// should not get called :
	virtual bool SupportsTexture(UTexture* Texture) const override { check(0); return true; };

	virtual bool ExportBinary(UObject* Object, const TCHAR* Type, FArchive& Ar, FFeedbackContext* Warn, int32 FileIndex = 0, uint32 PortFlags = 0) override;
	
};


UCLASS()
class UVirtualTextureBuilderExporterDDS : public UTextureExporterDDS
{
	GENERATED_UCLASS_BODY()
};