// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/**
 * A 2D texture containing lightmap coefficients.
 */

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Engine/Texture2D.h"
#include "LightMapTexture2D.generated.h"

/**
 * Bit-field flags that affects storage (e.g. packing, streaming) and other info about a lightmap.
 */
enum ELightMapFlags
{
	LMF_None			= 0,			// No flags
	LMF_Streamed		= 0x00000001,	// Lightmap should be placed in a streaming texture
};

UCLASS(MinimalAPI)
class ULightMapTexture2D : public UTexture2D
{
	GENERATED_UCLASS_BODY()

	//~ Begin UObject Interface.
	virtual void Serialize( FArchive& Ar ) override;
	virtual FString GetDesc() override;
	//~ End UObject Interface. 
	/** Bit-field with lightmap flags. */
	ELightMapFlags LightmapFlags;
};
