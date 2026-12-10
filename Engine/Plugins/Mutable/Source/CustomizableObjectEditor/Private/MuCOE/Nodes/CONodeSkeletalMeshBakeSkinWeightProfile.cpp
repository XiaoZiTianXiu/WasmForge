// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CONodeSkeletalMeshBakeSkinWeightProfile.h"

#include "CustomizableObjectNodeStaticString.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/GraphTraversal.h"
#include "MuCOE/RemapPins/CustomizableObjectNodeRemapPinsByPosition.h"
#include "ScopedTransaction.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CONodeSkeletalMeshBakeSkinWeightProfile)

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


FText UCONodeSkeletalMeshBakeSkinWeightProfile::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("CONodeSkeletalMeshBakeSkinWeightProfile_NodeTitle", "Skeletal Mesh Bake Skin Weight Profile");
}


FLinearColor UCONodeSkeletalMeshBakeSkinWeightProfile::GetNodeTitleColor() const
{
	return UEdGraphSchema_CustomizableObject::GetPinTypeColor(UEdGraphSchema_CustomizableObject::PC_SkeletalMesh);
}


FText UCONodeSkeletalMeshBakeSkinWeightProfile::GetTooltipText() const
{
	return LOCTEXT("CONodeSkeletalMeshBakeSkinWeightProfile_Tooltip", "Bakes Skin Weight Profiles into the skin weights of a Skeletal Mesh, in the order of the pins. The baked profiles are removed from the Skeletal Mesh.");
}


EAddPinNodeButtonLocation UCONodeSkeletalMeshBakeSkinWeightProfile::GetAddPinButtonNodeSide() const
{
	return EAddPinNodeButtonLocation::INPUT;
}


FText UCONodeSkeletalMeshBakeSkinWeightProfile::GetAddPinButtonText() const
{
	return LOCTEXT("CONodeSkeletalMeshBakeSkinWeightProfile_AddPinButton", "Add Skin Weight Profile");
}


FText UCONodeSkeletalMeshBakeSkinWeightProfile::GetAddPinButtonTooltipText() const
{
	return LOCTEXT("CONodeSkeletalMeshBakeSkinWeightProfile_AddPinButton_Tooltip", "Add a String pin to set the name of another Skin Weight Profile to bake.");
}


FText UCONodeSkeletalMeshBakeSkinWeightProfile::GetRemovePinButtonText() const
{
	return LOCTEXT("CONodeSkeletalMeshBakeSkinWeightProfile_RemovePin_Label", "Remove Skin Weight Profile");
}


FText UCONodeSkeletalMeshBakeSkinWeightProfile::GetRemovePinButtonTooltipText() const
{
	return LOCTEXT("CONodeSkeletalMeshBakeSkinWeightProfile_RemovePin_Tooltip", "Removes the selected Skin Weight Profile name pin.");
}


void UCONodeSkeletalMeshBakeSkinWeightProfile::AddPinFromUI()
{
	Super::AddPinFromUI();

	FScopedTransaction Transaction(LOCTEXT("CONodeSkeletalMeshBakeSkinWeightProfile_AddPinFromNodeUITransaction", "Add Skin Weight Profile pin from Node UI"));
	Modify();

	if (UEdGraphPin* NewProfileNamePin = CreateProfileNamePinForIndex(ProfilePins.Num()))
	{
		FCONodeSkeletalMeshBakeSkinWeightProfilePin& NewProfilePin = ProfilePins.AddDefaulted_GetRef();
		NewProfilePin.ProfileNamePin = NewProfileNamePin;

		GetGraph()->NotifyNodeChanged(this);
	}
}


bool UCONodeSkeletalMeshBakeSkinWeightProfile::CanPinBeRemoved(const UEdGraphPin& Pin) const
{
	// The node always keeps a profile to bake. Other pins can not be removed.
	return ProfilePins.Num() > 1
		&& FindProfilePinIndex(Pin) != INDEX_NONE
		&& !Pin.bOrphanedPin
		&& Pin.LinkedTo.IsEmpty();
}


bool UCONodeSkeletalMeshBakeSkinWeightProfile::CustomRemovePin(UEdGraphPin& Pin)
{
	// Search by identity (not by name). During a reconstruction the old pins get removed after ProfilePins has already been
	// rebuilt with the new pins, which share names with the old ones. Old pins will not be found and get removed without
	// touching the profiles.
	const int32 ProfilePinIndex = FindProfilePinIndex(Pin);

	const bool bPinWasRemoved = Super::CustomRemovePin(Pin);

	if (ProfilePinIndex != INDEX_NONE)
	{
		ProfilePins.RemoveAt(ProfilePinIndex);

		// Rename the remaining pins to keep them from having gaps on their numbering
		const int32 NumProfilePins = ProfilePins.Num();
		for (int32 Index = ProfilePinIndex; Index < NumProfilePins; ++Index)
		{
			if (UEdGraphPin* ProfileNamePin = ProfilePins[Index].ProfileNamePin.Get())
			{
				ProfileNamePin->PinName = *GenerateProfileNamePinName(Index);
			}
		}
	}

	return bPinWasRemoved;
}


bool UCONodeSkeletalMeshBakeSkinWeightProfile::CanRenamePin(const UEdGraphPin& Pin) const
{
	return FindProfilePinIndex(Pin) != INDEX_NONE;
}


EEditablePinNameBoxVisibilityPolicy UCONodeSkeletalMeshBakeSkinWeightProfile::GetEditablePinNameVisibilityPolicy(const UEdGraphPin& Pin) const
{
	return EEditablePinNameBoxVisibilityPolicy::HIDE_IF_LINKED;
}


FText UCONodeSkeletalMeshBakeSkinWeightProfile::GetPinEditableName(const UEdGraphPin& Pin) const
{
	const int32 ProfilePinIndex = FindProfilePinIndex(Pin);
	return ProfilePinIndex != INDEX_NONE ? FText::FromString(ProfilePins[ProfilePinIndex].ProfileName) : FText();
}


void UCONodeSkeletalMeshBakeSkinWeightProfile::SetPinEditableName(const UEdGraphPin& Pin, const FText& Value)
{
	const int32 ProfilePinIndex = FindProfilePinIndex(Pin);
	if (ProfilePinIndex != INDEX_NONE)
	{
		FScopedTransaction LocalTransaction(LOCTEXT("CONodeSkeletalMeshBakeSkinWeightProfile_SetProfileNameTransaction", "Change Skin Weight Profile Name"));
		Modify();

		ProfilePins[ProfilePinIndex].ProfileName = Value.ToString();
		PinEditableNameChangedDelegate.Broadcast(Pin, Value);
	}
}


TArray<FName> UCONodeSkeletalMeshBakeSkinWeightProfile::GetProfileNames(FMutableGraphGenerationContext& GenerationContext) const
{
	TArray<FName> ProfileNames;
	ProfileNames.Reserve(ProfilePins.Num());

	for (const FCONodeSkeletalMeshBakeSkinWeightProfilePin& ProfilePin : ProfilePins)
	{
		const UEdGraphPin* ProfileNamePin = ProfilePin.ProfileNamePin.Get();
		check(ProfileNamePin);

		// If no connection is found to the input name pin then use the value stored locally
		FName ProfileName = FName(ProfilePin.ProfileName);

		if (const UEdGraphPin* ConnectedPin = FollowInputPin(*ProfileNamePin))
		{
			ProfileName = NAME_None;

			if (const UEdGraphPin* SourceStringPin = GraphTraversal::FindIOPinSourceThroughMacroContext(*ConnectedPin, &GenerationContext.MacroNodesStack))
			{
				if (const UCustomizableObjectNodeStaticString* StringNode = Cast<UCustomizableObjectNodeStaticString>(SourceStringPin->GetOwningNode()))
				{
					// Use the value set in the connected Static string node
					ProfileName = FName(StringNode->Value);
				}
				else
				{
					GenerationContext.Log(LOCTEXT("SkinWeightProfileStringNodeTypeNotHandled", "Could not extract the profile name from the connected string providing node."), this, EMessageSeverity::Error);
					continue;
				}
			}
			else
			{
				GenerationContext.Log(LOCTEXT("SkinWeightProfileStringNodeFailed", "Could not find a linked String node."), this, EMessageSeverity::Error);
				continue;
			}
		}

		if (ProfileName.IsNone())
		{
			GenerationContext.Log(LOCTEXT("SkinWeightProfileMissingName", "Missing Skin Weight Profile name. The pin will be ignored."), this, EMessageSeverity::Warning);
			continue;
		}

		// Baking a profile discards it, a second bake of the same profile would do nothing.
		if (ProfileNames.Contains(ProfileName))
		{
			const FText Message = FText::Format(LOCTEXT("SkinWeightProfileRepeatedName", "Skin Weight Profile [{0}] is set more than once. It will only be baked once."), FText::FromName(ProfileName));
			GenerationContext.Log(Message, this, EMessageSeverity::Warning);
			continue;
		}

		ProfileNames.Add(ProfileName);
	}

	return ProfileNames;
}


void UCONodeSkeletalMeshBakeSkinWeightProfile::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	// Static pins
	SkeletalMeshPinReference = CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_SkeletalMesh);

	CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_SkeletalMesh);

	// Profile name pins. The node always has at least one profile to bake.
	if (ProfilePins.IsEmpty())
	{
		ProfilePins.AddDefaulted();
	}

	const int32 NumProfilePins = ProfilePins.Num();
	for (int32 Index = 0; Index < NumProfilePins; ++Index)
	{
		ProfilePins[Index].ProfileNamePin = CreateProfileNamePinForIndex(Index);
	}
}


UCustomizableObjectNodeRemapPins* UCONodeSkeletalMeshBakeSkinWeightProfile::CreateRemapPinsDefault() const
{
	return CreateRemapPinsByPosition();
}


int32 UCONodeSkeletalMeshBakeSkinWeightProfile::FindProfilePinIndex(const UEdGraphPin& Pin) const
{
	return ProfilePins.IndexOfByPredicate([&Pin](const FCONodeSkeletalMeshBakeSkinWeightProfilePin& ProfilePin)
	{
		return ProfilePin.ProfileNamePin.Get() == &Pin;
	});
}


FString UCONodeSkeletalMeshBakeSkinWeightProfile::GenerateProfileNamePinName(int32 Index)
{
	return FString::Printf(TEXT("Skin Weight Profile %d - Name"), Index);
}


UEdGraphPin* UCONodeSkeletalMeshBakeSkinWeightProfile::CreateProfileNamePinForIndex(int32 Index)
{
	// The index is only kept in the pin name.
	return CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_String, *GenerateProfileNamePinName(Index),
		LOCTEXT("CONodeSkeletalMeshBakeSkinWeightProfile_ProfileNamePinFriendlyName", "Skin Weight Profile Name"));
}


#undef LOCTEXT_NAMESPACE
