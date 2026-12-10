// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCOE/Nodes/CustomizableObjectNode.h"
#include "MuCOE/RemapPins/CustomizableObjectNodeRemapPinsByName.h"

#include "CONodeAnimClassLink.generated.h"

#define UE_API CUSTOMIZABLEOBJECTEDITOR_API

namespace ENodeTitleType { enum Type : int; }

class UCustomizableObjectNodeRemapPins;


/** PinData of a dynamic "Added" pin: stores the tag the Added Anim Class is linked under. */
UCLASS()
class UCONodeAnimClassLinkAddedPinData : public UCustomizableObjectNodePinData
{
	GENERATED_BODY()

public:

	UPROPERTY(EditAnywhere, Category = NoCategory)
	FName Tag;
};


/** Remap pins action for the Anim Class Link node.
 *
 * All dynamic "Added" pins share the same PinName ("Added"), so the default remap-by-name would
 * collapse every old Added pin onto the first new Added pin. Match Added pins by their tag instead. */
UCLASS()
class UCONodeAnimClassLinkRemapPins : public UCustomizableObjectNodeRemapPinsByName
{
	GENERATED_BODY()

public:

	virtual bool Equal(const UCustomizableObjectNode& Node, const UEdGraphPin& OldPin, const UEdGraphPin& NewPin) const override;
};


/** Links a set of Added Anim Classes onto a Base Anim Class, each under a tag
 *  (UAnimInstance::LinkAnimGraphByTag). Has a Base input, an Anim Class output, and a dynamic set of
 *  Added input pins, each with an editable tag text box. */
UCLASS(MinimalAPI)
class UCONodeAnimClassLink : public UCustomizableObjectNode
{
	GENERATED_BODY()

public:

	// UEdGraphNode interface
	UE_API virtual void AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins) override;
	UE_API virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	UE_API virtual FLinearColor GetNodeTitleColor() const override;
	UE_API virtual FText GetTooltipText() const override;

	// UCustomizableObjectNode interface
	UE_API virtual void BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion) override;
	UE_API virtual UCustomizableObjectNodeRemapPins* CreateRemapPinsDefault() const override;
	UE_API virtual bool HasPinViewer() const override;
	UE_API virtual EAddPinNodeButtonLocation GetAddPinButtonNodeSide() const override;
	virtual FText GetAddPinButtonText() const override;
	virtual FText GetAddPinButtonTooltipText() const override;
	UE_API virtual void AddPinFromUI() override;
	UE_API virtual bool CanPinBeRemoved(const UEdGraphPin& Pin) const override;
	UE_API virtual bool CustomRemovePin(UEdGraphPin& Pin) override;
	UE_API virtual bool CanRenamePin(const UEdGraphPin& Pin) const override;
	UE_API virtual EEditablePinNameBoxVisibilityPolicy GetEditablePinNameVisibilityPolicy(const UEdGraphPin& Pin) const override;
	UE_API virtual bool ShouldPinViewerShowPinEditableName(const UEdGraphPin& Pin) const override;
	UE_API virtual void SetPinEditableName(const UEdGraphPin& Pin, const FText& Value) override;
	UE_API virtual FText GetPinEditableName(const UEdGraphPin& Pin) const override;

	// Own interface
	UEdGraphPin* GetBasePin() const { return BasePin.Get(); }
	UEdGraphPin* GetOutputPin() const { return OutputPin.Get(); }
	const TArray<FEdGraphPinReference>& GetAddedPins() const { return AddedPins; }
	UE_API bool IsAddedPin(const UEdGraphPin& Pin) const;

private:
	UEdGraphPin* CreateAddedPin(UCONodeAnimClassLinkAddedPinData* InPinData);

public:

	UPROPERTY()
	FEdGraphPinReference OutputPin;

	UPROPERTY()
	FEdGraphPinReference BasePin;

	UPROPERTY()
	TArray<FEdGraphPinReference> AddedPins;
};

#undef UE_API
