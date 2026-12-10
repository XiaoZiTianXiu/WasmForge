// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCOE/Nodes/CustomizableObjectNode.h"
#include "MuCOE/RemapPins/CustomizableObjectNodeRemapPinsByName.h"

#include "CustomizableObjectNodeTextureLayer.generated.h"

namespace ENodeTitleType { enum Type : int; }

class FArchive;
class UCustomizableObjectNodeRemapPins;
class UEdGraph;
class UEdGraphPin;
class UObject;
struct FPropertyChangedEvent;


/**
 * Remap pins action for the Texture Layer node.
 *
 * The Layer and Mask input pins embed the layer index in their name ("Layer 0", "Mask 0", ...), so remapping
 * purely by name reconnects the wrong layers (or orphans still-connected ones) whenever a layer is inserted,
 * removed or reordered. The node records the exact old-to-new pin correspondence while it recreates the pins;
 * those pairings are applied here. Any remaining pins (Base, Texture) fall back to the by-name behaviour.
 */
UCLASS()
class UCustomizableObjectNodeRemapPinsByTextureLayer : public UCustomizableObjectNodeRemapPinsByName
{
	GENERATED_BODY()

public:
	/** Records an explicit old-to-new pin pairing captured during AllocateDefaultPins. Ignored if either pin is null. */
	void AddPinPair(UEdGraphPin* OldPin, UEdGraphPin* NewPin);

	virtual void RemapPins(const UCustomizableObjectNode& Node, const TArray<UEdGraphPin*>& OldPins, const TArray<UEdGraphPin*>& NewPins, TMap<UEdGraphPin*, UEdGraphPin*>& PinsToRemap, TArray<UEdGraphPin*>& PinsToOrphan) override;

private:
	/** Old pin -> new pin pairs for the indexed Layer/Mask pins. Only valid during a single node reconstruction. */
	TMap<UEdGraphPin*, UEdGraphPin*> ExplicitRemap;
};


UENUM()
enum ECustomizableObjectTextureLayerEffect : int
{
	COTLE_MODULATE			= 0 UMETA(DisplayName = "MODULATE"), 
	COTLE_MULTIPLY				UMETA(DisplayName = "MULTIPLY"), 
	COTLE_SOFTLIGHT				UMETA(DisplayName = "SOFTLIGHT"),
	COTLE_HARDLIGHT				UMETA(DisplayName = "HARDLIGHT"),
	COTLE_DODGE					UMETA(DisplayName = "DODGE"),
	COTLE_BURN					UMETA(DisplayName = "BURN"),
	COTLE_SCREEN				UMETA(DisplayName = "SCREEN"),
	COTLE_OVERLAY				UMETA(DisplayName = "OVERLAY"),
	COTLE_ALPHA_OVERLAY			UMETA(DisplayName = "LIGHTEN"),
	COTLE_NORMAL_COMBINE		UMETA(DisplayName = "BLEND NORMALS")
};


USTRUCT()
struct FCustomizableObjectTextureLayer
{
	GENERATED_USTRUCT_BODY()

	FCustomizableObjectTextureLayer()
	{
		Effect = COTLE_SOFTLIGHT;
	}

	UPROPERTY(EditAnywhere, Category=CustomizableObject)
	TEnumAsByte<ECustomizableObjectTextureLayerEffect> Effect;
	
	UPROPERTY()
	FEdGraphPinReference LayerPin;
	
	UPROPERTY()
	FEdGraphPinReference MaskPin;
};


UCLASS()
class UCustomizableObjectNodeTextureLayer : public UCustomizableObjectNode
{
public:
	GENERATED_BODY()

	UCustomizableObjectNodeTextureLayer();

	// UObject interface.
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual void Serialize(FArchive& Ar) override;
	
	// Begin EdGraphNode interface
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FLinearColor GetNodeTitleColor() const override;
	virtual FText GetTooltipText() const override;

	// UCustomizableObjectNode interface
	virtual void AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins) override;
	virtual void BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion) override;
	virtual TArray<FName> GetPinAllowedTypes(const UEdGraphPin& Pin) const override;

protected:
	virtual UCustomizableObjectNodeRemapPins* CreateRemapPinsDefault() const override;

public:
	UEdGraphPin* GetLayerPin(int32 Index) const
	{
		if (Layers.IsValidIndex(Index))
		{
			return Layers[Index].LayerPin.Get();
		}

		return nullptr;
	}

	UEdGraphPin* GetMaskPin(int32 Index) const
	{
		if (Layers.IsValidIndex(Index))
		{
			return Layers[Index].MaskPin.Get();
		}

		return nullptr;
	}

	
	int32 GetNumLayers() const
	{
		int32 Count = 0;

		for (const FCustomizableObjectTextureLayer& LayerObject : Layers)
		{
			const UEdGraphPin* LayerPin = LayerObject.LayerPin.Get();
			check(LayerPin);
			if (!LayerPin->bOrphanedPin)
			{
				Count++;
			}
		}

		return Count;
	}
	
	UPROPERTY()
	FEdGraphPinReference BasePin;
	
	/**  */
	UPROPERTY(EditAnywhere, Category=CustomizableObject)
	TArray<FCustomizableObjectTextureLayer> Layers;

private:
	UPROPERTY()
	FEdGraphPinReference OutputPinReference;
};

