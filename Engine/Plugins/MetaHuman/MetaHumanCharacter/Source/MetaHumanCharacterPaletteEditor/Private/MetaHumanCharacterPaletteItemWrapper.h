// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetaHumanCharacterPaletteItem.h"
#include "UObject/Object.h"

#include "MetaHumanCharacterPaletteItemWrapper.generated.h"

/**
 * A UObject wrapper for FMetaHumanCharacterPaletteItem, so that it can be edited in a 
 * Details panel.
 *
 * Layout for this object is provided by FMetaHumanCharacterPaletteItemWrapperCustomization.
 */
UCLASS()
class UMetaHumanCharacterPaletteItemWrapper : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Character", meta = (ShowOnlyInnerProperties))
	FMetaHumanCharacterPaletteItem Item;
};
