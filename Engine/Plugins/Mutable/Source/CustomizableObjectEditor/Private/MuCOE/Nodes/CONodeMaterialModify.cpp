// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CONodeMaterialModify.h"

#include "CustomizableObjectNodeStaticString.h"
#include "DetailsViewArgs.h"
#include "Modules/ModuleManager.h"
#include "MuCO/CustomizableObjectCustomVersion.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/GraphTraversal.h"
#include "PropertyEditorModule.h"
#include "ScopedTransaction.h"
#include "MuCOE/RemapPins/CustomizableObjectNodeRemapPinsByPosition.h"

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


namespace
{
	const FName ParameterPinBaseName = FName(TEXT("Parameter"));
	const FName ValueSuffix = FName(TEXT("Value"));
	const FName NameSuffix = FName(TEXT("Name"));
}


void UCONodeMaterialModifyParameterPinData::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	if (const FProperty* PropertyThatChanged = PropertyChangedEvent.Property)
	{
		if (PropertyThatChanged->GetFName() == GET_MEMBER_NAME_CHECKED(UCONodeMaterialModifyParameterPinData, LayerIndex))
		{
			CastChecked<UCustomizableObjectNode>(GetOuter())->ReconstructNode();
		}
		else if (PropertyThatChanged->GetFName() == GET_MEMBER_NAME_CHECKED(UCONodeMaterialModifyParameterPinData, bResetToDefault))
		{
			CastChecked<UCONodeMaterialModify>(GetOuter())->OnParameterPinResetChanged(*this);
		}
	}
}


FText UCONodeMaterialModify::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("ModifyMaterialNodeTitle","Material Modify");
}


FLinearColor UCONodeMaterialModify::GetNodeTitleColor() const
{
	return GetDefault<UEdGraphSchema_CustomizableObject>()->GetPinTypeColor(UEdGraphSchema_CustomizableObject::PC_Material);
}


FText UCONodeMaterialModify::GetTooltipText() const
{
	return LOCTEXT("ModifyMaterialNodeTooltip","Modifies a new material instance from the Reference Material. An unconnected parameter pin leaves the parameter unchanged. A pin can instead reset its parameter to the value of the material from the pin details.");
}


void UCONodeMaterialModify::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	// Input Material Pin
	const FName Type = UEdGraphSchema_CustomizableObject::PC_Material;
	const FName PinName = UEdGraphSchema_CustomizableObject::GetPinCategoryName(Type);
	const FText PinFriendlyName = UEdGraphSchema_CustomizableObject::GetPinCategoryFriendlyName(Type);

	MaterialPinRef = CustomCreatePin(EGPD_Input, Type, PinName, PinFriendlyName);

	//Output Material Pin
	CustomCreatePin(EGPD_Output, Type, PinName, PinFriendlyName);

	// Parameter pin pairs. Regenerate them from the old pins: the pin type and the pin data of the parameter pin may have changed.
	int32 ParameterPairIndex = 0;
	for (FCONodeMaterialModifyParameterPinPair& Pair : ParameterPinPairs)
	{
		const UEdGraphPin* OldParameterPin = Pair.ParameterValuePin.Get();
		check(OldParameterPin);

		const UCONodeMaterialModifyParameterPinData* OldPinData = Cast<UCONodeMaterialModifyParameterPinData>(GetPinData(*OldParameterPin));
		const int32 LayerIndex = OldPinData ? OldPinData->LayerIndex : -1;
		const bool bResetToDefault = OldPinData && OldPinData->bResetToDefault;

		// The pin data is copied from the old pin when the pins are remapped
		Pair.ParameterValuePin = CreateParameterPinForIndex(ParameterPairIndex, OldParameterPin->PinType.PinCategory, LayerIndex, bResetToDefault);
		Pair.ParameterNamePin = CreateParameterNamePinForIndex(ParameterPairIndex);

		ParameterPairIndex++;
	}
}


TSharedPtr<IDetailsView> UCONodeMaterialModify::CustomizePinDetails(const UEdGraphPin& Pin) const
{
	if (UCONodeMaterialModifyParameterPinData* PinData = Cast<UCONodeMaterialModifyParameterPinData>(GetPinData(Pin)))
	{
		FPropertyEditorModule& EditModule = FModuleManager::Get().GetModuleChecked<FPropertyEditorModule>("PropertyEditor");

		FDetailsViewArgs DetailsViewArgs;
		DetailsViewArgs.bAllowSearch = false;
		DetailsViewArgs.bHideSelectionTip = true;

		// Leave room for the property names, e.g. "Reset To Default", in the narrow pin menu.
		DetailsViewArgs.ColumnWidth = 0.5f;

		const TSharedRef<IDetailsView> SettingsView = EditModule.CreateDetailView(DetailsViewArgs);
		SettingsView->SetObject(PinData);

		return SettingsView;
	}
	else
	{
		return nullptr;
	}
}


bool UCONodeMaterialModify::HasPinViewer() const
{
	return true;
}


EAddPinNodeButtonLocation UCONodeMaterialModify::GetAddPinButtonNodeSide() const
{
	return EAddPinNodeButtonLocation::INPUT;
}


FText UCONodeMaterialModify::GetAddPinButtonText() const
{
	return LOCTEXT("MaterialModifyNode_AddPinButton", "Add Parameter");
}


FText UCONodeMaterialModify::GetAddPinButtonTooltipText() const
{
	return LOCTEXT("MaterialModifyNode_AddPinButton_Tooltip", "Add a new parameter pin pair to be able to set the texture, color or scalar for it to use, and a String pin to set the parameter name.");
}


FText UCONodeMaterialModify::GetRemovePinButtonText() const
{
	return LOCTEXT("MaterialModifyNode_RemovePinPair_Label", "Remove Parameter");
}


FText UCONodeMaterialModify::GetRemovePinButtonTooltipText() const
{
	return LOCTEXT("MaterialModifyNode_RemovePinPair_Tooltip", "Removes the selected Parameter value and name pins.");
}


UCustomizableObjectNodeRemapPins* UCONodeMaterialModify::CreateRemapPinsDefault() const
{
	return NewObject<UCustomizableObjectNodeRemapPinsByPosition>();
}


TArray<FName> UCONodeMaterialModify::GetAllowedPinViewerCreationTypes() const
{
	return { GetDefault<UEdGraphSchema_CustomizableObject>()->PC_Texture,
		GetDefault<UEdGraphSchema_CustomizableObject>()->PC_Texture_Object,
		GetDefault<UEdGraphSchema_CustomizableObject>()->PC_Color,
		GetDefault<UEdGraphSchema_CustomizableObject>()->PC_Float };
}


TArray<FName> UCONodeMaterialModify::GetPinAllowedTypes(const UEdGraphPin& Pin) const
{
	// Only the parameter value pins can change their type
	const FCONodeMaterialModifyParameterPinPair* Pair = FindPinPair(Pin);
	if (Pair && Pair->ParameterValuePin.Get() == &Pin)
	{
		const TArray<FName> PinAllowedTypes = GetAllowedPinViewerCreationTypes();
		check(PinAllowedTypes.Contains(Pin.PinType.PinCategory));

		return PinAllowedTypes;
	}
	else
	{
		return Super::GetPinAllowedTypes(Pin);
	}
}


void UCONodeMaterialModify::AddPinFromUI()
{
	Super::AddPinFromUI();

	FScopedTransaction Transaction(LOCTEXT("CONodeMaterialModify_AddPinFromNodeUITransaction", "Add Pin from Node UI"));
	Modify();

	const int32 NewPairIndex = ParameterPinPairs.Num();
	UEdGraphPin* NewParameterPin = CreateParameterPinForIndex(NewPairIndex, UEdGraphSchema_CustomizableObject::PC_Float, -1, false);
	UEdGraphPin* NewParameterNamePin = CreateParameterNamePinForIndex(NewPairIndex);

	if (NewParameterPin && NewParameterNamePin)
	{
		FCONodeMaterialModifyParameterPinPair NewPair;
		NewPair.ParameterValuePin = NewParameterPin;
		NewPair.ParameterNamePin = NewParameterNamePin;

		ParameterPinPairs.Add(NewPair);

		GetGraph()->NotifyNodeChanged(this);
	}
}


bool UCONodeMaterialModify::CanPinBeRemoved(const UEdGraphPin& Pin) const
{
	if (const FCONodeMaterialModifyParameterPinPair* Pair = FindPinPair(Pin))
	{
		const UEdGraphPin* ParameterPin = Pair->ParameterValuePin.Get();
		const UEdGraphPin* ParameterNamePin = Pair->ParameterNamePin.Get();
		check(ParameterPin && ParameterNamePin);

		return !ParameterPin->bOrphanedPin && !ParameterPin->LinkedTo.Num() && !ParameterNamePin->bOrphanedPin && !ParameterNamePin->LinkedTo.Num();
	}
	else
	{
		// A failure here would mean a non-orphaned parameter related pin is in the node but could not be found in the array of pairs.
		check(Pin.bOrphanedPin || (!IsParameterPin(Pin) && !IsParameterNamePin(Pin)));

		// Non-parameter related pins can not be removed
		return false;
	}
}


bool UCONodeMaterialModify::IsParameterPinReset(const UEdGraphPin& Pin) const
{
	const UCONodeMaterialModifyParameterPinData* PinData = Cast<UCONodeMaterialModifyParameterPinData>(GetPinData(Pin));
	return PinData && PinData->bResetToDefault;
}


void UCONodeMaterialModify::OnParameterPinResetChanged(const UCustomizableObjectNodePinData& PinData)
{
	// A pin that resets its parameter takes no value: drop its connection. The reconstruction refreshes its label and
	// makes it not connectable.
	for (UEdGraphPin* Pin : GetAllNonOrphanPins())
	{
		if (Pin && GetPinData(*Pin) == &PinData)
		{
			if (IsParameterPinReset(*Pin) && Pin->LinkedTo.Num() > 0)
			{
				Modify();
				Pin->BreakAllPinLinks(true);
			}

			break;
		}
	}

	ReconstructNode();
}


void UCONodeMaterialModify::BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion)
{
	Super::BackwardsCompatibleFixup(CustomizableObjectCustomVersion);

	if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::MaterialModifyNodeParameterNamePins)
	{
		// Pair each parameter pin with a new String pin for its name. The parameter name stays in the pin data of the parameter pin.
		check(ParameterPinPairs.Num() == 0);

		// Local copies of the naming, since it may change after this version
		const FName LocalValueSuffix = FName(TEXT("Value"));
		const FName LocalNameSuffix = FName(TEXT("Name"));

		auto GeneratePinName = [](const int32 PairIndex, const FName& Suffix) -> FString
		{
			const FName LocalParameterPinBaseName = FName(TEXT("Parameter"));
			return FString::Printf(TEXT("%s %d - %s"), *LocalParameterPinBaseName.ToString(), PairIndex, *Suffix.ToString());
		};
		auto GenerateParameterPinFriendlyName = [](const FName& PinCategory, const int32 LayerIndex) -> FText
		{
			// The pair index is only kept in the pin name. The node UI already groups each value + name pair visually.
			const FText TypeName = UEdGraphSchema_CustomizableObject::GetPinCategoryFriendlyName(PinCategory);

			if (LayerIndex == 0)
			{
				return FText::Format(LOCTEXT("BackgroundLayerText","{0} - Background"), TypeName);
			}
			else if (LayerIndex > 0)
			{
				return FText::Format(LOCTEXT("LayerText", "{0} - Layer {1}"), TypeName, FText::FromString(FString::FromInt(LayerIndex)));
			}
			else
			{
				return TypeName;
			}
		};
		auto GenerateParameterNamePinFriendlyName = []() -> FText
		{
			return LOCTEXT("ParameterNameGrouped_PinFriendlyName", "Parameter Name");
		};

		int32 ParameterPairIndex = 0;
		for (int32 PinIndex = 0; PinIndex < Pins.Num(); ++PinIndex)
		{
			UEdGraphPin* ParameterPin = Pins[PinIndex];

			if (!ParameterPin ||
				ParameterPin->bOrphanedPin ||
				ParameterPin->Direction != EEdGraphPinDirection::EGPD_Input ||
				ParameterPin == MaterialPinRef.Get())
			{
				continue;
			}

			const UCONodeMaterialModifyParameterPinData* PinData = Cast<UCONodeMaterialModifyParameterPinData>(GetPinData(*ParameterPin));
			if (!PinData)
			{
				continue;
			}

			// 1 ) Rename the parameter pin so it has the index of its pair
			ParameterPin->PinName = *GeneratePinName(ParameterPairIndex, LocalValueSuffix);
			ParameterPin->PinFriendlyName = GenerateParameterPinFriendlyName(ParameterPin->PinType.PinCategory, PinData->LayerIndex);

			// 2 ) Add the parameter name pin right after it
			UEdGraphPin* ParameterNamePin = CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_String,
				*GeneratePinName(ParameterPairIndex, LocalNameSuffix), GenerateParameterNamePinFriendlyName());
			check(ParameterNamePin);

			Pins.Remove(ParameterNamePin);
			Pins.Insert(ParameterNamePin, PinIndex + 1);
			++PinIndex;

			// Record the pair
			FCONodeMaterialModifyParameterPinPair& NewPair = ParameterPinPairs.AddDefaulted_GetRef();
			NewPair.ParameterValuePin = ParameterPin;
			NewPair.ParameterNamePin = ParameterNamePin;

			ParameterPairIndex++;
		}
	}

	if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::MaterialModifyNodeEmptyPinsLeaveUnchanged)
	{
		// An unconnected parameter pin used to reset the parameter to the value of the material. It now leaves it unchanged,
		// so the pins unconnected at this point keep resetting it through the explicit option.
		for (const FCONodeMaterialModifyParameterPinPair& Pair : ParameterPinPairs)
		{
			UEdGraphPin* ParameterPin = Pair.ParameterValuePin.Get();
			if (!ParameterPin || ParameterPin->bOrphanedPin || ParameterPin->LinkedTo.Num() > 0)
			{
				continue;
			}

			UCONodeMaterialModifyParameterPinData& PinData = GetPinData<UCONodeMaterialModifyParameterPinData>(*ParameterPin);
			PinData.bResetToDefault = true;
			ParameterPin->PinFriendlyName = GenerateParameterPinFriendlyName(ParameterPin->PinType.PinCategory, PinData.LayerIndex, true);
			ParameterPin->bNotConnectable = true;
		}
	}
}


bool UCONodeMaterialModify::CustomRemovePin(UEdGraphPin& Pin)
{
	// Search by identity (not by name). During a reconstruction the old pins get removed after ParameterPinPairs has already
	// been rebuilt with the new pins, which share names with the old ones. Old pins will not be found and get removed without
	// touching the pairs.
	const int32 ToRemovePairIndex = ParameterPinPairs.IndexOfByPredicate([&Pin](const FCONodeMaterialModifyParameterPinPair& Entry)
	{
		return Entry.ParameterValuePin.Get() == &Pin || Entry.ParameterNamePin.Get() == &Pin;
	});

	// A pair has been found, remove the two pins that form it
	if (ToRemovePairIndex != INDEX_NONE)
	{
		UEdGraphPin* ParameterPin = ParameterPinPairs[ToRemovePairIndex].ParameterValuePin.Get();
		UEdGraphPin* ParameterNamePin = ParameterPinPairs[ToRemovePairIndex].ParameterNamePin.Get();
		check(ParameterPin && ParameterNamePin);			// Will be null if the pin was removed too early

		UEdGraphPin* OtherPin = ParameterPin == &Pin ? ParameterNamePin : ParameterPin;

		// Remove this pin and report removal output
		const bool bTargetPinWasRemoved = Super::CustomRemovePin(Pin);
		// Remove the other pin too
		const bool bOtherPinWasRemoved = Super::CustomRemovePin(*OtherPin);
		check(bOtherPinWasRemoved);

		// Remove pair entry
		ParameterPinPairs.RemoveAt(ToRemovePairIndex);

		// Rename the remaining pins to keep them from having gaps on their numbering
		for (int32 PairIndex = ToRemovePairIndex; PairIndex < ParameterPinPairs.Num(); ++PairIndex)
		{
			const FCONodeMaterialModifyParameterPinPair& CurrentPair = ParameterPinPairs[PairIndex];

			CurrentPair.ParameterValuePin.Get()->PinName = *GenerateParameterPinName(PairIndex);
			CurrentPair.ParameterNamePin.Get()->PinName = *GenerateParameterNamePinName(PairIndex);

			// The friendly names do not have an index to keep in sync
		}

		return bTargetPinWasRemoved;
	}
	// Parameter unrelated pin or pin in the process of being destroyed by a fixup/reconstruct
	else
	{
		return Super::CustomRemovePin(Pin);
	}
}


TArray<FCustomizableObjectNodePinGroup> UCONodeMaterialModify::GetPinGroups() const
{
	TArray<FCustomizableObjectNodePinGroup> Groups;
	Groups.Reserve(ParameterPinPairs.Num());
	
	// Each parameter value + parameter name pin pair is shown in its own box
	for (const FCONodeMaterialModifyParameterPinPair& PinPair : ParameterPinPairs)
	{
		FCustomizableObjectNodePinGroup& PinGroup = Groups.AddDefaulted_GetRef();
		PinGroup.Title = LOCTEXT("SCONodeMaterialModify_ParameterPairTitle", "Parameter");
		PinGroup.Pins = { PinPair.ParameterValuePin.Get(), PinPair.ParameterNamePin.Get() };
	}
	
	return Groups;
}


FName UCONodeMaterialModify::GetParameterName(const FCONodeMaterialModifyParameterPinPair& PinPair, FMutableGraphGenerationContext& GenerationContext) const
{
	const UEdGraphPin* ParameterPin = PinPair.ParameterValuePin.Get();
	const UEdGraphPin* ParameterNamePin = PinPair.ParameterNamePin.Get();
	check(ParameterPin && ParameterNamePin);

	if (const UEdGraphPin* ConnectedPin = FollowInputPin(*ParameterNamePin))
	{
		if (const UEdGraphPin* SourceStringPin = GraphTraversal::FindIOPinSourceThroughMacroContext(*ConnectedPin, &GenerationContext.MacroNodesStack))
		{
			if (const UCustomizableObjectNodeStaticString* StringNode = Cast<UCustomizableObjectNodeStaticString>(SourceStringPin->GetOwningNode()))
			{
				// Use the value set in the connected Static string node
				return FName(StringNode->Value);
			}
			else
			{
				GenerationContext.Log(LOCTEXT("MaterialModifyStringNodeTypeNotHandled", "Could not extract the parameter name from the connected string providing node."), this, EMessageSeverity::Error);
				return NAME_None;
			}
		}
		else
		{
			GenerationContext.Log(LOCTEXT("MaterialModifyStringNodeNotFound", "Could not find a linked String node."), this, EMessageSeverity::Error);
			return NAME_None;
		}
	}
	else
	{
		return GetPinData<UCONodeMaterialModifyParameterPinData>(*ParameterPin).ParameterName;
	}
}


int32 UCONodeMaterialModify::GetPinParameterLayerIndex(const UEdGraphPin& Pin) const
{
	return GetPinData<UCONodeMaterialModifyParameterPinData>(Pin).LayerIndex;
}


TSoftObjectPtr<UTexture2D> UCONodeMaterialModify::GetTexturePinParameterReferenceTexture(const UEdGraphPin& Pin) const
{
	const UCONodeMaterialModifyTextureParamPinData& TextureParameterPnData = GetPinData<UCONodeMaterialModifyTextureParamPinData>(Pin);
	return TextureParameterPnData.ReferenceTexture;
}


int32 UCONodeMaterialModify::GetImagePinParameterUVIndex(const UEdGraphPin& Pin) const
{
	const UCONodeMaterialModifyTextureParamPinData& TextureParameterPnData = GetPinData<UCONodeMaterialModifyTextureParamPinData>(Pin);
	switch(TextureParameterPnData.UVLayoutMode)
	{
	case EMaterialModifyUVLayoutMode::Ignore:
		return UCONodeSkeletalMeshSectionPinDataImage::UV_LAYOUT_IGNORE;
	case EMaterialModifyUVLayoutMode::Index:
		return TextureParameterPnData.UVLayout;
	default:
		unimplemented();
	}

	return UCONodeSkeletalMeshSectionPinDataImage::UV_LAYOUT_IGNORE;
}


void UCONodeMaterialModify::GetMaterialTextureParameterPins(TArray<FEdGraphPinReference>& OutTextureParameterPins) const
{
	TArray<UEdGraphPin*> AllNonOrphanPins = GetAllNonOrphanPins();

	for (UEdGraphPin* NonOrphanPin : AllNonOrphanPins)
	{
		if (NonOrphanPin &&
			NonOrphanPin->Direction == EGPD_Input &&
			NonOrphanPin->PinType.PinCategory == GetDefault<UEdGraphSchema_CustomizableObject>()->PC_Texture)
		{
			check(GetPinData(*NonOrphanPin)->IsA<UCONodeMaterialModifyTextureParamPinData>());
			OutTextureParameterPins.Add(NonOrphanPin);
		}
	}
}


bool UCONodeMaterialModify::CanRenamePin(const UEdGraphPin& Pin) const
{
	// The name is set in the parameter name pin
	const FCONodeMaterialModifyParameterPinPair* Pair = FindPinPair(Pin);
	return Pair && Pair->ParameterNamePin.Get() == &Pin;
}


EEditablePinNameBoxVisibilityPolicy UCONodeMaterialModify::GetEditablePinNameVisibilityPolicy(const UEdGraphPin& Pin) const
{
	return EEditablePinNameBoxVisibilityPolicy::HIDE_IF_LINKED;
}


void UCONodeMaterialModify::SetPinEditableName(const UEdGraphPin& Pin, const FText& Value)
{
	const FCONodeMaterialModifyParameterPinPair* Pair = FindPinPair(Pin);
	if (Pair && Pair->ParameterNamePin.Get() == &Pin)
	{
		// The name is stored in the pin data of the parameter pin
		UCONodeMaterialModifyParameterPinData& PinData = GetPinData<UCONodeMaterialModifyParameterPinData>(*Pair->ParameterValuePin.Get());

		FScopedTransaction LocalTransaction(LOCTEXT("UCONodeMaterialModify_SetNamePinEditableNameTransaction", "Change Pin Name"));
		PinData.Modify();

		PinData.ParameterName = FName{Value.ToString()};
		PinEditableNameChangedDelegate.Broadcast(Pin, Value);
	}
	else
	{
		Super::SetPinEditableName(Pin, Value);
	}
}


FText UCONodeMaterialModify::GetPinEditableName(const UEdGraphPin& Pin) const
{
	const FCONodeMaterialModifyParameterPinPair* Pair = FindPinPair(Pin);
	if (Pair && Pair->ParameterNamePin.Get() == &Pin)
	{
		return FText::FromName(GetPinData<UCONodeMaterialModifyParameterPinData>(*Pair->ParameterValuePin.Get()).ParameterName);
	}

	return Super::GetPinEditableName(Pin);
}


bool UCONodeMaterialModify::IsParameterPin(const UEdGraphPin& Pin) const
{
	// By type: each role has its own. The pairs can not be used: they may not have all the pins, e.g. before a fixup.
	return Pin.Direction == EGPD_Input && GetAllowedPinViewerCreationTypes().Contains(Pin.PinType.PinCategory);
}


bool UCONodeMaterialModify::IsParameterNamePin(const UEdGraphPin& Pin) const
{
	return Pin.Direction == EGPD_Input && Pin.PinType.PinCategory == UEdGraphSchema_CustomizableObject::PC_String;
}


const FCONodeMaterialModifyParameterPinPair* UCONodeMaterialModify::FindPinPair(const UEdGraphPin& Pin) const
{
	const UEdGraphPin* PinPtr = &Pin;
	return ParameterPinPairs.FindByPredicate([PinPtr](const FCONodeMaterialModifyParameterPinPair& Entry)
	{
		return Entry.ParameterValuePin.Get() == PinPtr || Entry.ParameterNamePin.Get() == PinPtr;
	});
}


FString UCONodeMaterialModify::GenerateParameterPinName(int32 Index) const
{
	return FString::Printf(TEXT("%s %d - %s"), *ParameterPinBaseName.ToString(), Index, *ValueSuffix.ToString());
}


FText UCONodeMaterialModify::GenerateParameterPinFriendlyName(const FName& PinCategory, int32 LayerIndex, bool bResetToDefault) const
{
	// The pair index is only kept in the pin name. The node UI already groups each value + name pair visually.
	const FText TypeName = UEdGraphSchema_CustomizableObject::GetPinCategoryFriendlyName(PinCategory);

	FText FriendlyName;
	if (LayerIndex == 0)
	{
		FriendlyName = FText::Format(LOCTEXT("BackgroundLayerText","{0} - Background"), TypeName);
	}
	else if (LayerIndex > 0)
	{
		FriendlyName = FText::Format(LOCTEXT("LayerText", "{0} - Layer {1}"), TypeName, FText::FromString(FString::FromInt(LayerIndex)));
	}
	else
	{
		FriendlyName = TypeName;
	}

	if (bResetToDefault)
	{
		FriendlyName = FText::Format(LOCTEXT("ResetParameterText", "{0} (Reset)"), FriendlyName);
	}

	return FriendlyName;
}


FString UCONodeMaterialModify::GenerateParameterNamePinName(int32 Index) const
{
	return FString::Printf(TEXT("%s %d - %s"), *ParameterPinBaseName.ToString(), Index, *NameSuffix.ToString());
}


FText UCONodeMaterialModify::GenerateParameterNamePinFriendlyName() const
{
	return LOCTEXT("ParameterNameGrouped_PinFriendlyName", "Parameter Name");
}


UEdGraphPin* UCONodeMaterialModify::CreateParameterPinForIndex(int32 Index, const FName& PinCategory, int32 LayerIndex, bool bResetToDefault)
{
	UCONodeMaterialModifyParameterPinData* PinData = nullptr;

	if (PinCategory == UEdGraphSchema_CustomizableObject::PC_Float)
	{
		PinData = NewObject<UCONodeMaterialModifyScalarParamPinData>(this);
	}
	else if (PinCategory == UEdGraphSchema_CustomizableObject::PC_Texture)
	{
		PinData = NewObject<UCONodeMaterialModifyTextureParamPinData>(this);
	}
	else if (PinCategory == UEdGraphSchema_CustomizableObject::PC_Texture_Object)
	{
		PinData = NewObject<UCONodeMaterialModifyPassthroughTextureParamPinData>(this);
	}
	else if (PinCategory == UEdGraphSchema_CustomizableObject::PC_Color)
	{
		PinData = NewObject<UCONodeMaterialModifyColorParamPinData>(this);
	}

	check(PinData);

	// Needed by the friendly name. The rest of the pin data is copied from the old pin when the pins are remapped.
	PinData->LayerIndex = LayerIndex;
	PinData->bResetToDefault = bResetToDefault;

	const FString Name = GenerateParameterPinName(Index);
	const FText FriendlyName = GenerateParameterPinFriendlyName(PinCategory, LayerIndex, bResetToDefault);
	UEdGraphPin* Pin = CustomCreatePin(EGPD_Input, PinCategory, *Name, FriendlyName, PinData);
	Pin->bNotConnectable = bResetToDefault;
	return Pin;
}


UEdGraphPin* UCONodeMaterialModify::CreateParameterNamePinForIndex(int32 Index)
{
	const FString Name = GenerateParameterNamePinName(Index);
	const FText FriendlyName = GenerateParameterNamePinFriendlyName();
	return CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_String, *Name, FriendlyName);
}


#undef LOCTEXT_NAMESPACE
