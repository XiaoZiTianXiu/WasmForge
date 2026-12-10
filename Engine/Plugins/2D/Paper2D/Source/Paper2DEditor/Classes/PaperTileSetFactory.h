// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

/**
 * Factory for tile sets
 */

#include "Factories/Factory.h"
#include "PaperTileSetFactory.generated.h"

UCLASS()
class UPaperTileSetFactory : public UFactory
{
	GENERATED_UCLASS_BODY()

	// Initial texture to create the tile set from (Can be nullptr)
	class UTexture2D* InitialTexture;

	// UFactory interface
	virtual UObject* FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	// End of UFactory interface
};
