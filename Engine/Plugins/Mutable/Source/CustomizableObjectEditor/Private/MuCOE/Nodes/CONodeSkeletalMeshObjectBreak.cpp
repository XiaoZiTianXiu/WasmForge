// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CONodeSkeletalMeshObjectBreak.h"

#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "ScopedTransaction.h"
#include "MuCO/CustomizableObjectCustomVersion.h"
#include "MuCOE/RemapPins/CustomizableObjectNodeRemapPinsByPosition.h"

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"

namespace
{
	const FName ObjectBreakMaterialSlotName = TEXT("Material Slot");
}

FText UCONodeSkeletalMeshObjectBreak::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("UCONodeSkeletalMeshObjectBreak_NodeTitle","Skeletal Mesh Object Break");
}


FText UCONodeSkeletalMeshObjectBreak::GetTooltipText() const
{
	return Super::GetTooltipText();
}


FLinearColor UCONodeSkeletalMeshObjectBreak::GetNodeTitleColor() const
{
	return UEdGraphSchema_CustomizableObject::GetPinTypeColor(UEdGraphSchema_CustomizableObject::PC_SkeletalMesh_Object);
}


void UCONodeSkeletalMeshObjectBreak::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	// Passthrough skm input
	InputPassthroughMesh = CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_SkeletalMesh_Object);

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
		
		if (UCONodeSkeletalMeshObjectBreakPinData* PinData = Cast<UCONodeSkeletalMeshObjectBreakPinData>(GetPinData(*Pin)))
		{
			CreateMaterialOutputPin(PinData);
		}
	}
}

void UCONodeSkeletalMeshObjectBreak::BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion)
{
	Super::BackwardsCompatibleFixup(CustomizableObjectCustomVersion);

	if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::SkeletalMeshBreakMaterialPinType)
	{
		InputPassthroughMesh.Get()->PinType.PinCategory = UEdGraphSchema_CustomizableObject::PC_SkeletalMesh_Object;
	}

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

	if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::SkeletalMeshNodesPostProcessAnimBlueprintPins)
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


FText UCONodeSkeletalMeshObjectBreak::GetPinEditableName(const UEdGraphPin& Pin) const
{
	const UCustomizableObjectNodePinData* PinData = GetPinData(Pin);
	if (const UCONodeSkeletalMeshObjectBreakPinData* CastedPinData = Cast<UCONodeSkeletalMeshObjectBreakPinData>(PinData))
	{
		return FText::FromName(CastedPinData->TargetMaterialSlotName);
	}

	return Super::GetPinEditableName(Pin);
}


void UCONodeSkeletalMeshObjectBreak::SetPinEditableName(const UEdGraphPin& Pin, const FText& Value)
{
	UCustomizableObjectNodePinData* PinData = GetPinData(Pin);
	if (UCONodeSkeletalMeshObjectBreakPinData* CastedPinData = Cast<UCONodeSkeletalMeshObjectBreakPinData>(PinData))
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


bool UCONodeSkeletalMeshObjectBreak::HasPinViewer() const
{
	return true;
}


EAddPinNodeButtonLocation UCONodeSkeletalMeshObjectBreak::GetAddPinButtonNodeSide() const
{
	return EAddPinNodeButtonLocation::OUTPUT;
}


FText UCONodeSkeletalMeshObjectBreak::GetAddPinButtonText() const
{
	return LOCTEXT("SkeletalMeshObjectBreakNode_AddPinButton", "Add Material pin");
}


FText UCONodeSkeletalMeshObjectBreak::GetAddPinButtonTooltipText() const
{
	return LOCTEXT("SkeletalMeshObjectBreakNode_AddPinButton_Tooltip", "Add a Material Pin to set the Material from the provided Material Slot name.");
}


EEditablePinNameBoxVisibilityPolicy UCONodeSkeletalMeshObjectBreak::GetEditablePinNameVisibilityPolicy(const UEdGraphPin& Pin) const
{
	return EEditablePinNameBoxVisibilityPolicy::ALWAYS_VISIBLE;
}


void UCONodeSkeletalMeshObjectBreak::AddPinFromUI()
{
	FScopedTransaction Transaction(LOCTEXT("UCONodeSkeletalMeshBreak_AddPinFromNodeUITransaction", "Add Material Output Pin from Node UI"));
	Modify();

	UCONodeSkeletalMeshObjectBreakPinData* PinData = NewObject<UCONodeSkeletalMeshObjectBreakPinData>(this);
	if (CreateMaterialOutputPin(PinData))
	{
		GetGraph()->NotifyNodeChanged(this);
	}
}


bool UCONodeSkeletalMeshObjectBreak::CanPinBeRemoved(const UEdGraphPin& Pin) const
{
	const bool bCanPinBeRemoved = !Pin.LinkedTo.Num() && !Pin.bOrphanedPin;
	if (!bCanPinBeRemoved)
	{
		return false;
	}
	
	return IsMaterialOutputPin(Pin);
}


bool UCONodeSkeletalMeshObjectBreak::CustomRemovePin(UEdGraphPin& Pin)
{
	OutputMaterialPins.Remove(&Pin);
	return Super::CustomRemovePin(Pin);
}


bool UCONodeSkeletalMeshObjectBreak::CanRenamePin(const UEdGraphPin& Pin) const
{
	return IsMaterialOutputPin(Pin);
}


bool UCONodeSkeletalMeshObjectBreak::CreateMaterialOutputPin(UCONodeSkeletalMeshObjectBreakPinData* InPinData)
{
	if (UEdGraphPin* NewPin = CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Material, ObjectBreakMaterialSlotName, LOCTEXT("MaterialSlot", "Material Slot"), InPinData))
	{
		OutputMaterialPins.Add(NewPin);
		return true;
	}
	
	return false;
}


UCustomizableObjectNodeRemapPins* UCONodeSkeletalMeshObjectBreak::CreateRemapPinsDefault() const
{
	return Super::CreateRemapPinsByPosition();
}


bool UCONodeSkeletalMeshObjectBreak::IsMaterialOutputPin(const UEdGraphPin& Pin) const
{
	return Pin.Direction == EEdGraphPinDirection::EGPD_Output && Pin.PinType.PinCategory == UEdGraphSchema_CustomizableObject::PC_Material && Pin.PinName == ObjectBreakMaterialSlotName;
}




#undef LOCTEXT_NAMESPACE
