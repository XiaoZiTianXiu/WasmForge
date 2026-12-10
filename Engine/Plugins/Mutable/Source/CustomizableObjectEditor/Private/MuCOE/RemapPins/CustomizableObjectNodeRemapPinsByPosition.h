// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCOE/RemapPins/CustomizableObjectNodeRemapPins.h"

#include "CustomizableObjectNodeRemapPinsByPosition.generated.h"

class UEdGraphPin;
class UObject;


/**
 * Remap pins by position.
 *
 * Remap pins by their relative order. Output pins and input pins get remapped independently.
 *
 * Use inheritance is a node requires a set of special rules when remapping by position.
 */
UCLASS()
class UCustomizableObjectNodeRemapPinsByPosition : public UCustomizableObjectNodeRemapPins
{
public:
	GENERATED_BODY()

	virtual void RemapPins(const UCustomizableObjectNode& Node, const TArray<UEdGraphPin*>& OldPins, const TArray<UEdGraphPin*>& NewPins, TMap<UEdGraphPin*, UEdGraphPin*>& PinsToRemap, TArray<UEdGraphPin*>& PinsToOrphan) override;
};
