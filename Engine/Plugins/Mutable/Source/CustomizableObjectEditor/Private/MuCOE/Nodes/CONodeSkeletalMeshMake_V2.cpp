// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CONodeSkeletalMeshMake_V2.h"

#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "ScopedTransaction.h"
#include "MuCO/CustomizableObjectCustomVersion.h"
#include "MuCOE/RemapPins/CustomizableObjectNodeRemapPinsByPosition.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CONodeSkeletalMeshMake_V2)


#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


void UCONodeSkeletalMeshMake_V2::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	// Inputs
	OverlayMaterialPin = CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_Material, TEXT("Overlay Material"), LOCTEXT("OverlayMaterial", "Overlay Material"));
	OverlayMaterialMaxDrawDistancePin = CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_Float, TEXT("Overlay Material Max Draw Distance"), LOCTEXT("OverlayMaterialMaxDrawDistance", "Overlay Material Max Draw Distance"));
	PostProcessAnimBPPin = CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_AnimClass, TEXT("Post Process Anim Blueprint"), LOCTEXT("PostProcessAnimBP", "Post Process Anim Blueprint"));
	
	constexpr uint16 MinAmountOfLODPins = 1;
	const uint16 NumLODs = !LODPins.IsEmpty() ? LODPins.Num() : MinAmountOfLODPins;
	LODPins.Empty(NumLODs);
	for (uint16 LODIndex = 0; LODIndex < NumLODs; ++LODIndex)
	{
		const FString LODName = GetNameForLODPin(LODIndex);
		UEdGraphPin* LODPin = CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_MeshSection, FName(*LODName), FText::FromString(LODName));
		LODPin->PinType.ContainerType = EPinContainerType::Array;

		LODPins.Add(LODPin);
	}
	
	// Output
	SkeletalMeshPin = CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_SkeletalMesh);
}


UCustomizableObjectNodeRemapPins* UCONodeSkeletalMeshMake_V2::CreateRemapPinsDefault() const
{
	return CreateRemapPinsByPosition();
}


EAddPinNodeButtonLocation UCONodeSkeletalMeshMake_V2::GetAddPinButtonNodeSide() const
{
	return EAddPinNodeButtonLocation::INPUT;
}


FText UCONodeSkeletalMeshMake_V2::GetAddPinButtonText() const
{
	return LOCTEXT("SkeletalMeshMakeNode_AddPinButton", "Add LOD pin");
}


FText UCONodeSkeletalMeshMake_V2::GetAddPinButtonTooltipText() const
{
	return LOCTEXT("SkeletalMeshMakeNode_AddPinButton_Tooltip", "Add a new LOD pin to be able to set the meshes a LOD will have.");
}


void UCONodeSkeletalMeshMake_V2::AddPinFromUI()
{
	Super::AddPinFromUI();

	FScopedTransaction Transaction(LOCTEXT("CONodeMutableSkeletalMeshMake_AddPinFromNodeUITransaction", "Add Pin from Node UI"));
	Modify();
	
	const FString LODName = GetNameForLODPin(LODPins.Num());
	UEdGraphPin* LODPin = CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_MeshSection, FName(*LODName), FText::FromString(LODName));
	LODPin->PinType.ContainerType = EPinContainerType::Array;

	LODPins.Add(LODPin);
	
	GetGraph()->NotifyNodeChanged(this);
}


bool UCONodeSkeletalMeshMake_V2::CanPinBeRemoved(const UEdGraphPin& Pin) const
{
	// Disallow the removal of already connected pins (to prevent human error)
	// Only allow the removal of a pin if that pin is one definning a lod there are more than one LODs available (0 LODs is not a valid option)
	return Pin.Direction == EGPD_Input && LODPins.Num() > 1 && !Pin.LinkedTo.Num() && !Pin.bOrphanedPin  && LODPins.Contains(&Pin);
}


bool UCONodeSkeletalMeshMake_V2::CustomRemovePin(UEdGraphPin& Pin)
{
	const FEdGraphPinReference InPinReference (&Pin);
	const bool bCouldRemovePin = Super::CustomRemovePin(Pin);
	if (bCouldRemovePin && LODPins.Remove(InPinReference))
	{
		ReconstructNode();
	}
	return bCouldRemovePin;
}


void UCONodeSkeletalMeshMake_V2::BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion)
{
	Super::BackwardsCompatibleFixup(CustomizableObjectCustomVersion);
	
	if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::SkeletalMeshMakeOverlayPin)
	{
		// Add an overlay material pin after the SkeletalMesh input pin so it gets to be on top of the Material slot pins
		
		// Warning : This node can get spawned by a backwards compatibility fixup which, when calling AllocateDefaultPins will already set the OverlayMaterialPin so only run this code
		// if we know that the pin has not yet been set.
		if (!OverlayMaterialPin.Get())
		{
			check(!OverlayMaterialMaxDrawDistancePin.Get());
			
			// Get the index of the first LOD pin
			
			check(LODPins.Num() >= 1);																	// There must be at least one LOD pin set and that will be the first on the node
			check(Pins.IsValidIndex(0));																// The first pin must be the first LOD Pin
			check(LODPins.Find(FEdGraphPinReference(Pins[0])) == 0);
			constexpr int32 FirstLODPinIndex = 0;														// Known as we are the ones building the node
		
			// Add the pin just before that pin (as it happens when creating a new node)
		
			UEdGraphPin* NewMaterialOverlayMaxDrawDistancePin = CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_Float, TEXT("Overlay Material Max Draw Distance"), LOCTEXT("OverlayMaterialMaxDrawDistance", "Overlay Material Max Draw Distance"));
			OverlayMaterialMaxDrawDistancePin = NewMaterialOverlayMaxDrawDistancePin;
			Pins.Remove(NewMaterialOverlayMaxDrawDistancePin);
			Pins.Insert(NewMaterialOverlayMaxDrawDistancePin, FirstLODPinIndex);
			
			UEdGraphPin* NewMaterialOverlayPin = CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_Material, "Overlay Material", LOCTEXT("Overlay Material", "Overlay Material"));;
			OverlayMaterialPin = NewMaterialOverlayPin;
			Pins.Remove(NewMaterialOverlayPin);
			Pins.Insert(NewMaterialOverlayPin, FirstLODPinIndex);
		}
	}

	else if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::SkeletalMeshNodesPostProcessAnimBlueprintPins)
	{
		// Nodes spawned by older fixups already have the pin (AllocateDefaultPins).
		if (!PostProcessAnimBPPin.Get())
		{
			// The pins are remapped by position: add the new pin where AllocateDefaultPins creates it, right after the overlay pins.
			const int32 OverlayMaterialMaxDrawDistancePinIndex = Pins.Find(OverlayMaterialMaxDrawDistancePin.Get());
			check(OverlayMaterialMaxDrawDistancePinIndex != INDEX_NONE);

			FCreatePinParams PinParams;
			PinParams.Index = OverlayMaterialMaxDrawDistancePinIndex + 1;

			const FName LocalPostProcessAnimBPPinName(TEXT("Post Process Anim Blueprint"));
			PostProcessAnimBPPin = CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_AnimClass, LocalPostProcessAnimBPPinName,
				LOCTEXT("PostProcessAnimBP", "Post Process Anim Blueprint"), PinParams);
		}
	}
}


FText UCONodeSkeletalMeshMake_V2::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("CONodeMutableSkeletalMeshMake_NodeTitle", "Skeletal Mesh Make");
}


FLinearColor UCONodeSkeletalMeshMake_V2::GetNodeTitleColor() const
{
	return UEdGraphSchema_CustomizableObject::GetPinTypeColor(UEdGraphSchema_CustomizableObject::PC_SkeletalMesh);
}

#undef LOCTEXT_NAMESPACE
