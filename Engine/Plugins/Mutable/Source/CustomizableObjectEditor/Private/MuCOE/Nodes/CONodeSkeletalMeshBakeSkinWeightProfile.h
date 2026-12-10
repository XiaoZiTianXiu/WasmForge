// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCOE/GenerateMutableSource/GenerateMutableSource.h"
#include "MuCOE/Nodes/CustomizableObjectNode.h"

#include "CONodeSkeletalMeshBakeSkinWeightProfile.generated.h"

class UCustomizableObjectNodeRemapPins;


/** A Skin Weight Profile to bake: its name pin and the name used when the pin is not connected. */
USTRUCT()
struct FCONodeSkeletalMeshBakeSkinWeightProfilePin
{
	GENERATED_BODY()

	/** Name of the Skin Weight Profile to bake. */
	UPROPERTY()
	FEdGraphPinReference ProfileNamePin;

	/** Name of the Skin Weight Profile to bake, used when the profile name pin is not connected. */
	UPROPERTY()
	FString ProfileName;
};


/** Bakes Skin Weight Profiles into the skin weights of a Skeletal Mesh and discards the baked profiles. */
UCLASS()
class UCONodeSkeletalMeshBakeSkinWeightProfile : public UCustomizableObjectNode
{
public:
	GENERATED_BODY()

	// EdGraphNode interface
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FLinearColor GetNodeTitleColor() const override;
	virtual FText GetTooltipText() const override;

	// UCustomizableObjectNode interface
	virtual EAddPinNodeButtonLocation GetAddPinButtonNodeSide() const override;
	virtual FText GetAddPinButtonText() const override;
	virtual FText GetAddPinButtonTooltipText() const override;
	virtual FText GetRemovePinButtonText() const override;
	virtual FText GetRemovePinButtonTooltipText() const override;
	virtual void AddPinFromUI() override;
	virtual bool CanPinBeRemoved(const UEdGraphPin& Pin) const override;
	virtual bool CustomRemovePin(UEdGraphPin& Pin) override;
	virtual bool CanRenamePin(const UEdGraphPin& Pin) const override;
	virtual EEditablePinNameBoxVisibilityPolicy GetEditablePinNameVisibilityPolicy(const UEdGraphPin& Pin) const override;
	virtual FText GetPinEditableName(const UEdGraphPin& Pin) const override;
	virtual void SetPinEditableName(const UEdGraphPin& Pin, const FText& Value) override;

	/**
	 * Get the names of the profiles to bake, in the order of the pins. For each pin, if a string node is connected its
	 * value is used, otherwise the value stored locally (the one set when the pin is not connected). Pins without a
	 * name and repeated names are skipped.
	 * @param GenerationContext The compilation generation context.
	 * @return The names of the Skin Weight Profiles to bake.
	 */
	TArray<FName> GetProfileNames(FMutableGraphGenerationContext& GenerationContext) const;

protected:

	// UCustomizableObjectNode interface
	virtual void AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins) override;
	virtual UCustomizableObjectNodeRemapPins* CreateRemapPinsDefault() const override;

private:

	/** Index in ProfilePins of the profile that uses the pin, INDEX_NONE if it is not a profile name pin. */
	int32 FindProfilePinIndex(const UEdGraphPin& Pin) const;

	static FString GenerateProfileNamePinName(int32 Index);

	UEdGraphPin* CreateProfileNamePinForIndex(int32 Index);

public:

	/** Input skeletal mesh with the Skin Weight Profiles to bake. */
	UPROPERTY()
	FEdGraphPinReference SkeletalMeshPinReference;

private:

	/** Skin Weight Profiles to bake. The node always has at least one. */
	UPROPERTY()
	TArray<FCONodeSkeletalMeshBakeSkinWeightProfilePin> ProfilePins;
};
