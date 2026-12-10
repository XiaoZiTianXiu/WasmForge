// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CONodeSkeletalMeshBreak_V2.h"

#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "ScopedTransaction.h"
#include "MuCO/CustomizableObjectCustomVersion.h"
#include "MuCOE/RemapPins/CustomizableObjectNodeRemapPinsByPosition.h"

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"

namespace
{
	const FName MaterialSlotName = TEXT("Material Slot");
}

FText UCONodeSkeletalMeshBreak_V2::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("UCONodeSkeletalMeshBreak_NodeTitle","Skeletal Mesh Break");
}


FText UCONodeSkeletalMeshBreak_V2::GetTooltipText() const
{
	return Super::GetTooltipText();
}


FLinearColor UCONodeSkeletalMeshBreak_V2::GetNodeTitleColor() const
{
	return UEdGraphSchema_CustomizableObject::GetPinTypeColor(UEdGraphSchema_CustomizableObject::PC_SkeletalMesh);
}


void UCONodeSkeletalMeshBreak_V2::BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion)
{
	Super::BackwardsCompatibleFixup(CustomizableObjectCustomVersion);
	
	if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::SkeletalMeshBreakOverlayMaterialPin)
	{
		// To avoid remapping shenanigans just add a new pin for the overlay material (it will be the last one) and then search the first pin in the OutputMaterialPins and use its index as the place where to add the overlay material pin
		check(OverlayMaterialPin.Get() == nullptr);
		
		auto CreateOverlayMaterialPin = [&]()-> UEdGraphPin*
		{
			return CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Material, TEXT("Overlay Material"),LOCTEXT("OverlayMaterial", "Overlay Material"));
		};
		auto CreateOverlayMaterialMaxDrawDistancePin = [&]() -> UEdGraphPin*
		{
			return CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Float, TEXT("Overlay Material Max Draw Distance"), LOCTEXT("OverlayMaterialMaxDrawDistance", "Overlay Material Max Draw Distance"));
		};
		
		if (OutputMaterialPins.Num() == 0)
		{	
			OverlayMaterialPin = CreateOverlayMaterialPin();
			OverlayMaterialMaxDrawDistancePin = CreateOverlayMaterialMaxDrawDistancePin();
		}
		else
		{
			// Create the new pin, will be the last one of the pins in the output (we do not want that)
			int32 RemovedEntriesCount = INDEX_NONE;
			
			UEdGraphPin* LocalOverlayMaterialPin = CreateOverlayMaterialPin();
			RemovedEntriesCount = Pins.Remove(LocalOverlayMaterialPin);
			check(RemovedEntriesCount == 1);
			
			UEdGraphPin* LocalOverlayMaxDrawDistancePin = CreateOverlayMaterialMaxDrawDistancePin();
			RemovedEntriesCount = Pins.Remove(LocalOverlayMaxDrawDistancePin);
			check(RemovedEntriesCount == 1);
			
			int32 FirstOutputPinIndex = INDEX_NONE;
			{
				const int32 PinCount = Pins.Num();
				for (int32 PinIndex = 0; PinIndex < PinCount ; PinIndex++)
				{
					UEdGraphPin* PinAtIndex = Pins[PinIndex];
					check(PinAtIndex);
			
					if (PinAtIndex->Direction == EEdGraphPinDirection::EGPD_Output)
					{
						FirstOutputPinIndex = PinIndex;
						break;
					}
				}
			}
			
			// Target insertion index found at this point, add the pin where it belongs
			check(FirstOutputPinIndex != INDEX_NONE);
			Pins.Insert(LocalOverlayMaxDrawDistancePin, FirstOutputPinIndex);
			Pins.Insert(LocalOverlayMaterialPin, FirstOutputPinIndex);
			
			OverlayMaterialPin = LocalOverlayMaterialPin;
			OverlayMaterialMaxDrawDistancePin = LocalOverlayMaxDrawDistancePin;
		}
	}

	else if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::SkeletalMeshNodesPostProcessAnimBlueprintPins)
	{
		// The pins are remapped by position: add the new pin where AllocateDefaultPins creates it, right after the overlay pins.
		check(PostProcessAnimBPPin.Get() == nullptr);

		const int32 OverlayMaterialMaxDrawDistancePinIndex = Pins.Find(OverlayMaterialMaxDrawDistancePin.Get());
		check(OverlayMaterialMaxDrawDistancePinIndex != INDEX_NONE);

		FCreatePinParams PinParams;
		PinParams.Index = OverlayMaterialMaxDrawDistancePinIndex + 1;

		const FName LocalPostProcessAnimBPPinName(TEXT("Post Process Anim Blueprint"));
		PostProcessAnimBPPin = CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_AnimClass, LocalPostProcessAnimBPPinName,
			LOCTEXT("PostProcessAnimBP", "Post Process Anim Blueprint"), PinParams);
	}
}


void UCONodeSkeletalMeshBreak_V2::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	// Passthrough skm input
	InputPassthroughMesh = CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_SkeletalMesh);
	
	OverlayMaterialPin = CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Material, TEXT("Overlay Material"), LOCTEXT("OverlayMaterial", "Overlay Material"));
	OverlayMaterialMaxDrawDistancePin = CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Float, TEXT("Overlay Material Max Draw Distance"), LOCTEXT("OverlayMaterialMaxDrawDistance", "Overlay Material Max Draw Distance"));
	PostProcessAnimBPPin = CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_AnimClass, TEXT("Post Process Anim Blueprint"), LOCTEXT("PostProcessAnimBP", "Post Process Anim Blueprint"));
	
	// Regenerate the new pins from the old pin's PinData which may have changed
	OutputMaterialPins.Reset();

	// Get old pins
	TArray<UEdGraphPin*> AllNonOrphanPins = GetAllNonOrphanPins();
	for (const UEdGraphPin* Pin : AllNonOrphanPins)
	{
		if (!IsMaterialOutputPin(*Pin))
		{
			continue;
		}
		
		if (UCONodeSkeletalMeshBreakPinData_V2* PinData = Cast<UCONodeSkeletalMeshBreakPinData_V2>(GetPinData(*Pin)))
		{
			CreateMaterialOutputPin(PinData);
		}
	}
}


FText UCONodeSkeletalMeshBreak_V2::GetPinEditableName(const UEdGraphPin& Pin) const
{
	const UCustomizableObjectNodePinData* PinData = GetPinData(Pin);
	if (const UCONodeSkeletalMeshBreakPinData_V2* CastedPinData = Cast<UCONodeSkeletalMeshBreakPinData_V2>(PinData))
	{
		return FText::FromName(CastedPinData->TargetMaterialSlotName);
	}

	return Super::GetPinEditableName(Pin);
}


void UCONodeSkeletalMeshBreak_V2::SetPinEditableName(const UEdGraphPin& Pin, const FText& Value)
{
	UCustomizableObjectNodePinData* PinData = GetPinData(Pin);
	if (UCONodeSkeletalMeshBreakPinData_V2* CastedPinData = Cast<UCONodeSkeletalMeshBreakPinData_V2>(PinData))
	{
		FScopedTransaction LocalTransaction(LOCTEXT("UCONodeSkeletalMeshBreak_SetNamePinEditableNameTransaction", "Change Pin Name"));
		CastedPinData->Modify();
		
		CastedPinData->TargetMaterialSlotName = FName{Value.ToString()};
		PinEditableNameChangedDelegate.Broadcast(Pin, Value);
	}
	else
	{
		Super::SetPinEditableName(Pin, Value);
	}
}


bool UCONodeSkeletalMeshBreak_V2::HasPinViewer() const
{
	return true;
}


EAddPinNodeButtonLocation UCONodeSkeletalMeshBreak_V2::GetAddPinButtonNodeSide() const
{
	return EAddPinNodeButtonLocation::OUTPUT;
}


FText UCONodeSkeletalMeshBreak_V2::GetAddPinButtonText() const
{
	return LOCTEXT("SkeletalMeshBreakNode_AddPinButton", "Add Material pin");
}


FText UCONodeSkeletalMeshBreak_V2::GetAddPinButtonTooltipText() const
{
	return LOCTEXT("NodeSkeletalMeshBreak_AddPinButton_Tooltip", "Add a Material Pin to get the Material from the provided Material Slot name.");
}


EEditablePinNameBoxVisibilityPolicy UCONodeSkeletalMeshBreak_V2::GetEditablePinNameVisibilityPolicy(const UEdGraphPin& Pin) const
{
	return EEditablePinNameBoxVisibilityPolicy::ALWAYS_VISIBLE;
}


void UCONodeSkeletalMeshBreak_V2::AddPinFromUI()
{
	FScopedTransaction Transaction(LOCTEXT("UCONodeSkeletalMeshBreak_AddPinFromNodeUITransaction", "Add Material Output Pin from Node UI"));
	Modify();

	UCONodeSkeletalMeshBreakPinData_V2* PinData = NewObject<UCONodeSkeletalMeshBreakPinData_V2>(this);
	if (CreateMaterialOutputPin(PinData))
	{
		GetGraph()->NotifyNodeChanged(this);
	}
}


bool UCONodeSkeletalMeshBreak_V2::CanPinBeRemoved(const UEdGraphPin& Pin) const
{
	const bool bCanPinBeRemoved = !Pin.LinkedTo.Num() && !Pin.bOrphanedPin;
	if (!bCanPinBeRemoved)
	{
		return false;
	}
	
	return IsMaterialOutputPin(Pin);
}


bool UCONodeSkeletalMeshBreak_V2::CustomRemovePin(UEdGraphPin& Pin)
{
	OutputMaterialPins.Remove(&Pin);
	return Super::CustomRemovePin(Pin);
}


bool UCONodeSkeletalMeshBreak_V2::CanRenamePin(const UEdGraphPin& Pin) const
{
	return IsMaterialOutputPin(Pin);
}


bool UCONodeSkeletalMeshBreak_V2::CreateMaterialOutputPin(UCONodeSkeletalMeshBreakPinData_V2* InPinData)
{
	if (UEdGraphPin* NewPin = CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Material, MaterialSlotName, LOCTEXT("MaterialSlot", "Material Slot"), InPinData))
	{
		OutputMaterialPins.Add(NewPin);
		return true;
	}
	
	return false;
}


UCustomizableObjectNodeRemapPins* UCONodeSkeletalMeshBreak_V2::CreateRemapPinsDefault() const
{
	return Super::CreateRemapPinsByPosition();
}


bool UCONodeSkeletalMeshBreak_V2::IsMaterialOutputPin(const UEdGraphPin& Pin) const
{
	return Pin.Direction == EEdGraphPinDirection::EGPD_Output && Pin.PinType.PinCategory == UEdGraphSchema_CustomizableObject::PC_Material && Pin.PinName == MaterialSlotName;
}




#undef LOCTEXT_NAMESPACE
