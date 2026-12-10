// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCOE/RemapPins/CustomizableObjectNodeRemapPins.h"

#include "CustomizableObjectNodeRemapPinsByName.generated.h"

class UEdGraphPin;
class UObject;
struct FEdGraphPinType;


/** 
 * Remap pins by name.
 * 
 * Remap pins by the field Pin->PinName. Output pins and input pins get remapped independently.
 * 
 * Use inheritance is a node requires a set of special rules when remapping by name.
 */
UCLASS()
class UCustomizableObjectNodeRemapPinsByName : public UCustomizableObjectNodeRemapPins
{
public:
	GENERATED_BODY()

	virtual bool Equal(const UCustomizableObjectNode& Node, const UEdGraphPin& OldPin, const UEdGraphPin& NewPin) const;
	
	virtual void RemapPins(const UCustomizableObjectNode& Node, const TArray<UEdGraphPin*>& OldPins, const TArray<UEdGraphPin*>& NewPins, TMap<UEdGraphPin*, UEdGraphPin*>& PinsToRemap, TArray<UEdGraphPin*>& PinsToOrphan) override;

protected:

	/** Pin type equality, except that a pin with the removed passthrough texture category matches a Texture Object pin.
	 * Old pins keep that category until the PassthroughTexturePinsAsObjects fixup, and earlier fixups reconstruct nodes with Texture Object pins. */
	static bool PinTypesMatch(const FEdGraphPinType& OldPinType, const FEdGraphPinType& NewPinType);
};
