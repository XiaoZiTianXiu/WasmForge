// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/Set.h"
#include "Containers/UnrealString.h"

struct FSoftObjectPath;
class UMaterialInterface;

/**
 * Represents a material that exposes named parameters for override purpose.
 * Note that this can be a Material or a MaterialInstance.
 */
class DATASMITHTRANSLATOR_API FDatasmithReferenceMaterial
{
public:
	FDatasmithReferenceMaterial();

	void FromMaterial( UMaterialInterface* InMaterial );
	void FromSoftObjectPath( const FSoftObjectPath& InObjectPath );

	UMaterialInterface* GetMaterial() const { return Material; }

	bool IsValid() const { return Material != nullptr; }

	TSet< FString > VectorParams;
	TSet< FString > ScalarParams;
	TSet< FString > TextureParams;
#if WITH_EDITORONLY_DATA
	TSet< FString > BoolParams;
#endif

private:
	UMaterialInterface* Material;
};
