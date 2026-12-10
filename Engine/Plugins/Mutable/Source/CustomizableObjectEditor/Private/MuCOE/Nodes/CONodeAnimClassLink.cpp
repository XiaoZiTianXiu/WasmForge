// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CONodeAnimClassLink.h"

#include "MuCO/CustomizableObjectCustomVersion.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "ScopedTransaction.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CONodeAnimClassLink)

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


bool UCONodeAnimClassLinkRemapPins::Equal(const UCustomizableObjectNode& Node, const UEdGraphPin& OldPin, const UEdGraphPin& NewPin) const
{
	const UCONodeAnimClassLinkAddedPinData* OldPinData = Cast<UCONodeAnimClassLinkAddedPinData>(Node.GetPinData(OldPin));
	const UCONodeAnimClassLinkAddedPinData* NewPinData = Cast<UCONodeAnimClassLinkAddedPinData>(Node.GetPinData(NewPin));

	// Both are dynamic Added pins: they share the same PinName, so match them by tag instead.
	if (OldPinData && NewPinData)
	{
		return OldPinData->Tag == NewPinData->Tag &&
			OldPin.PinType == NewPin.PinType &&
			OldPin.Direction == NewPin.Direction;
	}

	// Base and Output pins: fall back to the default remap-by-name behaviour.
	return Super::Equal(Node, OldPin, NewPin);
}


UCustomizableObjectNodeRemapPins* UCONodeAnimClassLink::CreateRemapPinsDefault() const
{
	return NewObject<UCONodeAnimClassLinkRemapPins>();
}


void UCONodeAnimClassLink::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	OutputPin = CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_AnimClass, TEXT("Anim Class"),
		LOCTEXT("AnimClass", "Anim Class"));

	BasePin = CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_AnimClass, TEXT("Base"),
		LOCTEXT("Base", "Base"));

	// Regenerate the dynamic Added pins from the old pins.
	AddedPins.Reset();
	const TArray<UEdGraphPin*> AllPins = GetAllNonOrphanPins();
	for (const UEdGraphPin* OldPin : AllPins)
	{
		check(OldPin);

		if (OldPin->Direction != EEdGraphPinDirection::EGPD_Input)
		{
			continue;
		}

		if (UCONodeAnimClassLinkAddedPinData* OldPinData = Cast<UCONodeAnimClassLinkAddedPinData>(GetPinData(*OldPin)))
		{
			UCONodeAnimClassLinkAddedPinData* PinData = NewObject<UCONodeAnimClassLinkAddedPinData>(this);
			PinData->Tag = OldPinData->Tag;

			const UEdGraphPin* NewPin = CreateAddedPin(PinData);
			AddedPins.Add(NewPin);
		}
	}
}


void UCONodeAnimClassLink::BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion)
{
	Super::BackwardsCompatibleFixup(CustomizableObjectCustomVersion);

	if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::AnimClassPinCategory)
	{
		for (UEdGraphPin* Pin : Pins)
		{
			if (Pin->PinType.PinCategory == UEdGraphSchema_CustomizableObject::PC_AnimClass_Passthrough)
			{
				Pin->PinType.PinCategory = UEdGraphSchema_CustomizableObject::PC_AnimClass;
			}
		}
	}
}


FText UCONodeAnimClassLink::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("Anim_Class_Link", "Anim Class Link");
}


FLinearColor UCONodeAnimClassLink::GetNodeTitleColor() const
{
	const UEdGraphSchema_CustomizableObject* Schema = GetDefault<UEdGraphSchema_CustomizableObject>();
	return Schema->GetPinTypeColor(UEdGraphSchema_CustomizableObject::PC_AnimClass);
}


FText UCONodeAnimClassLink::GetTooltipText() const
{
	return LOCTEXT("Anim_Class_Link_Tooltip", "Links one or more Anim Classes onto a base Anim Class by tag (LinkAnimGraphByTag).");
}


bool UCONodeAnimClassLink::HasPinViewer() const
{
	return true;
}


EAddPinNodeButtonLocation UCONodeAnimClassLink::GetAddPinButtonNodeSide() const
{
	return EAddPinNodeButtonLocation::INPUT;
}


FText UCONodeAnimClassLink::GetAddPinButtonText() const
{
	return LOCTEXT("AnimClassLinkNode_AddPinButton", "Add Anim Class pin");
}


FText UCONodeAnimClassLink::GetAddPinButtonTooltipText() const
{
	return LOCTEXT("AnimClassLinkNodeNode_AddPinButton_Tooltip", "Add an Anim Class Pin to be able to link an Anim Class with the Base one.");
}


void UCONodeAnimClassLink::AddPinFromUI()
{
	Super::AddPinFromUI();

	FScopedTransaction Transaction(LOCTEXT("UCONodeAnimClassLink_AddPinFromNodeUITransaction", "Add Pin from Node UI"));
	Modify();

	UCONodeAnimClassLinkAddedPinData* PinData = NewObject<UCONodeAnimClassLinkAddedPinData>(this);

	if (const UEdGraphPin* NewPin = CreateAddedPin(PinData))
	{
		AddedPins.Add(NewPin);
		GetGraph()->NotifyNodeChanged(this);
	}
}


bool UCONodeAnimClassLink::CanPinBeRemoved(const UEdGraphPin& Pin) const
{
	const bool bCanPinBeRemoved = !Pin.LinkedTo.Num() && !Pin.bOrphanedPin;
	if (!bCanPinBeRemoved)
	{
		return false;
	}

	return IsAddedPin(Pin);
}


bool UCONodeAnimClassLink::CustomRemovePin(UEdGraphPin& Pin)
{
	AddedPins.Remove(&Pin);
	return Super::CustomRemovePin(Pin);
}


bool UCONodeAnimClassLink::CanRenamePin(const UEdGraphPin& Pin) const
{
	return IsAddedPin(Pin) || Super::CanRenamePin(Pin);
}


EEditablePinNameBoxVisibilityPolicy UCONodeAnimClassLink::GetEditablePinNameVisibilityPolicy(const UEdGraphPin& Pin) const
{
	if (IsAddedPin(Pin))
	{
		return EEditablePinNameBoxVisibilityPolicy::ALWAYS_VISIBLE;
	}

	return Super::GetEditablePinNameVisibilityPolicy(Pin);
}


bool UCONodeAnimClassLink::ShouldPinViewerShowPinEditableName(const UEdGraphPin& Pin) const
{
	if (IsAddedPin(Pin))
	{
		return true;
	}

	return Super::ShouldPinViewerShowPinEditableName(Pin);
}


void UCONodeAnimClassLink::SetPinEditableName(const UEdGraphPin& Pin, const FText& Value)
{
	if (IsAddedPin(Pin))
	{
		if (UCONodeAnimClassLinkAddedPinData* PinData = CastChecked<UCONodeAnimClassLinkAddedPinData>(GetPinData(Pin)))
		{
			const FName NewTag = FName{Value.ToString()};
			if (NewTag != PinData->Tag)
			{
				FScopedTransaction LocalTransaction(LOCTEXT("UCONodeAnimClassLink_SetTagTransaction", "Change Anim Class Link Tag"));
				PinData->Modify();

				PinData->Tag = NewTag;

				// Tell the listeners that this pin editable name has changed
				PinEditableNameChangedDelegate.Broadcast(Pin, Value);
			}
		}
	}
	else
	{
		Super::SetPinEditableName(Pin, Value);
	}
}


FText UCONodeAnimClassLink::GetPinEditableName(const UEdGraphPin& Pin) const
{
	if (IsAddedPin(Pin))
	{
		if (const UCONodeAnimClassLinkAddedPinData* PinData = Cast<UCONodeAnimClassLinkAddedPinData>(GetPinData(Pin)))
		{
			return FText::FromName(PinData->Tag);
		}
	}

	return Super::GetPinEditableName(Pin);
}


bool UCONodeAnimClassLink::IsAddedPin(const UEdGraphPin& Pin) const
{
	return AddedPins.Contains(&Pin);
}


UEdGraphPin* UCONodeAnimClassLink::CreateAddedPin(UCONodeAnimClassLinkAddedPinData* InPinData)
{
	const FName NewPinName = TEXT("Added");
	return CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_AnimClass, NewPinName,
		LOCTEXT("Added", "Added"), InPinData);
}

#undef LOCTEXT_NAMESPACE
