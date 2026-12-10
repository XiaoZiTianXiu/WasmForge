// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CustomizableObjectNodeMacroInstance.h"

#include "Editor.h"
#include "MuCO/CustomizableObjectCustomVersion.h"
#include "MuCOE/CustomizableObjectMacroLibrary/CustomizableObjectMacroLibraryEditor.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/Nodes/CustomizableObjectNodeTunnel.h"
#include "Subsystems/AssetEditorSubsystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CustomizableObjectNodeMacroInstance)

#define LOCTEXT_NAMESPACE "CustomizableObjectNodeMacroInstance"


bool UCustomizableObjectNodeMacroInstanceRemapPins::Equal(const UCustomizableObjectNode& Node, const UEdGraphPin& OldPin, const UEdGraphPin& NewPin) const
{
	const UCustomizableObjectNodeMacroInstancePinData* PinDataOldPin = Cast<UCustomizableObjectNodeMacroInstancePinData>(Node.GetPinData(OldPin));
	const UCustomizableObjectNodeMacroInstancePinData* PinDataNewPin = Cast<UCustomizableObjectNodeMacroInstancePinData>(Node.GetPinData(NewPin));

	return PinDataOldPin->VariableId == PinDataNewPin->VariableId && OldPin.PinType.PinCategory == NewPin.PinType.PinCategory;
}


void UCustomizableObjectNodeMacroInstanceRemapPins::RemapPins(const UCustomizableObjectNode& Node, const TArray<UEdGraphPin*>& OldPins, const TArray<UEdGraphPin*>& NewPins, TMap<UEdGraphPin*, UEdGraphPin*>& PinsToRemap, TArray<UEdGraphPin*>& PinsToOrphan)
{
	for (UEdGraphPin* OldPin : OldPins)
	{
		bool bFound = false;

		for (UEdGraphPin* NewPin : NewPins)
		{
			if (Equal(Node, *OldPin, *NewPin))
			{
				bFound = true;

				PinsToRemap.Add(OldPin, NewPin);
				break;
			}
		}

		if (!bFound && OldPin->LinkedTo.Num())
		{
			PinsToOrphan.Add(OldPin);
		}
	}
}


UCustomizableObjectNodeMacroInstanceRemapPins* UCustomizableObjectNodeMacroInstance::CreateRemapPinsDefault() const
{
	return NewObject<UCustomizableObjectNodeMacroInstanceRemapPins>();
}


FText UCustomizableObjectNodeMacroInstance::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	if (TitleType == ENodeTitleType::ListView || !ParentMacro)
	{
		return LOCTEXT("MacroInstanceNodeTitle", "Macro Instance");
	}
	else
	{
		FFormatNamedArguments Args;
		Args.Add(TEXT("MacroInstanceName"), FText::FromName(ParentMacro->Name));

		return FText::Format(LOCTEXT("MeshSection_Title", "{MacroInstanceName}\nMacro Instance"), Args);
	}
}


FText UCustomizableObjectNodeMacroInstance::GetTooltipText() const
{
	if (ParentMacroLibrary && ParentMacro)
	{
		FString Tooltip = ParentMacro->Name.ToString() + ":\n" + ParentMacro->Description;
		return FText::FromString(Tooltip);
	}

	return LOCTEXT("MacroInstanceNodeTooltip", "Macro Instance");
}


FLinearColor UCustomizableObjectNodeMacroInstance::GetNodeTitleColor() const
{
	return FLinearColor(0.15f, 0.15f, 0.15f);
}


bool UCustomizableObjectNodeMacroInstance::CanUserDeleteNode() const
{
	return true;
}


UObject* UCustomizableObjectNodeMacroInstance::GetJumpTargetForDoubleClick() const
{
	if (ParentMacroLibrary && ParentMacro)
	{
		return ParentMacroLibrary;
	}

	return nullptr;
}


bool UCustomizableObjectNodeMacroInstance::CanJumpToDefinition() const
{
	return ParentMacroLibrary && ParentMacro;
}


void UCustomizableObjectNodeMacroInstance::JumpToDefinition() const
{
	// Open the editor for the Macro library
	GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(GetJumpTargetForDoubleClick());

	// Find the editor we just opened
	IAssetEditorInstance* AssetEditor = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->FindEditorForAsset(ParentMacroLibrary, false);

	// Set the Parent Macro to edit
	if (FCustomizableObjectMacroLibraryEditor* Editor = static_cast<FCustomizableObjectMacroLibraryEditor*>(AssetEditor))
	{
		Editor->SetSelectedMacro(ParentMacro, true);
	}
}


void UCustomizableObjectNodeMacroInstance::BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion)
{
	Super::BackwardsCompatibleFixup(CustomizableObjectCustomVersion);

	if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::MacroPinsFollowUniqueVariableNames && ParentMacroLibrary && ParentMacro)
	{
		// The Macro Library's PostLoad makes the variable names unique (UniqueMacroAndVariableNames); it must run before the pins read them
		ParentMacroLibrary->ConditionalPostLoad();
		for (UEdGraphPin* Pin : Pins)
		{
			const UCustomizableObjectNodePinData* NodePinData = GetPinData(*Pin);
			const UCustomizableObjectNodeMacroInstancePinData* PinData = Cast<UCustomizableObjectNodeMacroInstancePinData>(NodePinData);
			if (!PinData)
			{
				continue;
			}

			const TObjectPtr<UCustomizableObjectMacroInputOutput>* Variable = ParentMacro->InputOutputs.FindByPredicate(
				[PinData](const UCustomizableObjectMacroInputOutput* Candidate) -> bool
				{
					return Candidate && Candidate->UniqueId == PinData->VariableId;
				});
			if (Variable && !(*Variable)->Name.IsEqual(Pin->PinName, ENameCase::CaseSensitive))
			{
				Pin->PinName = (*Variable)->Name;
				Pin->PinFriendlyName = FText::FromName((*Variable)->Name);
			}
		}
	}
}


void UCustomizableObjectNodeMacroInstance::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	if (ParentMacroLibrary && ParentMacro)
	{
		for (const UCustomizableObjectMacroInputOutput* Variable : ParentMacro->InputOutputs)
		{
			EEdGraphPinDirection PinDirection = Variable->Type == ECOMacroIOType::COMVT_Input ? EEdGraphPinDirection::EGPD_Input : EEdGraphPinDirection::EGPD_Output;
			UCustomizableObjectNodeMacroInstancePinData* PinData = NewObject<UCustomizableObjectNodeMacroInstancePinData>(this);
			PinData->VariableId = Variable->UniqueId;

			const FName PinName = Variable->Name;
			CustomCreatePin(PinDirection, Variable->PinCategoryType, PinName, FText::FromName(PinName), PinData);
		}
	}
}


bool UCustomizableObjectNodeMacroInstance::IsNodeOutDatedAndNeedsRefresh()
{
	// Each pin shows a variable of the macro, with its name and type, and each variable has a pin
	const bool bOutdated = [this]() -> bool
	{
		if (IsParentMacroRemoved())
		{
			return true;
		}

		if (!ParentMacroLibrary || !ParentMacro)
		{
			return false;
		}

		int32 NumVariablePins = 0;
		for (const UEdGraphPin* Pin : Pins)
		{
			const UCustomizableObjectNodePinData* NodePinData = GetPinData(*Pin);
			const UCustomizableObjectNodeMacroInstancePinData* PinData = Cast<UCustomizableObjectNodeMacroInstancePinData>(NodePinData);
			if (Pin->bOrphanedPin || !PinData)
			{
				continue;
			}

			const TObjectPtr<UCustomizableObjectMacroInputOutput>* Variable = ParentMacro->InputOutputs.FindByPredicate(
				[PinData](const UCustomizableObjectMacroInputOutput* Candidate) -> bool
				{
					return Candidate && Candidate->UniqueId == PinData->VariableId;
				});
			if (!Variable || !(*Variable)->Name.IsEqual(Pin->PinName, ENameCase::CaseSensitive) || (*Variable)->PinCategoryType != Pin->PinType.PinCategory)
			{
				return true;
			}

			++NumVariablePins;
		}

		return NumVariablePins != ParentMacro->InputOutputs.Num();
	}();

	// Remove previous compilation warnings
	if (!bOutdated && bHasCompilerMessage)
	{
		RemoveWarnings();
		GetGraph()->NotifyGraphChanged();
	}
	// SetRefreshNodeWarning keeps an existing message, but the reason can change (e.g. the macro is then removed)
	else if (bOutdated && bHasCompilerMessage && ErrorMsg != GetRefreshMessage())
	{
		ErrorMsg = GetRefreshMessage();
		GetGraph()->NotifyGraphChanged();
	}

	return bOutdated;
}


FString UCustomizableObjectNodeMacroInstance::GetRefreshMessage() const
{
	if (IsParentMacroRemoved())
	{
		return TEXT("The macro of this node was removed from its Macro Library. Choose another macro.");
	}

	return TEXT("The inputs or outputs of the macro changed. Refresh the node.");
}


bool UCustomizableObjectNodeMacroInstance::IsParentMacroRemoved() const
{
	if (!ParentMacroLibrary)
	{
		return false;
	}

	// In memory the node still points to the removed macro. Once reloaded it points to none, but keeps the pins of its variables.
	if (ParentMacro)
	{
		return !ParentMacroLibrary->Macros.Contains(ParentMacro);
	}

	return Pins.ContainsByPredicate([this](const UEdGraphPin* Pin) -> bool
	{
		const UCustomizableObjectNodePinData* NodePinData = GetPinData(*Pin);
		return !Pin->bOrphanedPin && Cast<UCustomizableObjectNodeMacroInstancePinData>(NodePinData);
	});
}


void UCustomizableObjectNodeMacroInstance::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FName PropertyName = PropertyChangedEvent.MemberProperty ? PropertyChangedEvent.MemberProperty->GetFName() : NAME_None;

	if (PropertyName == GET_MEMBER_NAME_CHECKED(UCustomizableObjectNodeMacroInstance, ParentMacroLibrary))
	{
		ParentMacro = nullptr;
		ReconstructNode();
	}
}


UEdGraphPin* UCustomizableObjectNodeMacroInstance::GetMacroTunnelPin(ECOMacroIOType IONodeType, const FName& PinName) const
{
	UEdGraphPin* MacroIOPin = nullptr;

	if (ParentMacroLibrary && ParentMacro)
	{
		// Input Node contains output pins and output Node contains input pins!
		EEdGraphPinDirection PinDirection = IONodeType == ECOMacroIOType::COMVT_Input ? EEdGraphPinDirection::EGPD_Output : EEdGraphPinDirection::EGPD_Input;
		const UCustomizableObjectNodeTunnel* OutputNode = ParentMacro->GetIONode(IONodeType);
		check(OutputNode);

		MacroIOPin = OutputNode->FindPin(PinName, PinDirection);
	}

	if (!MacroIOPin || MacroIOPin->bOrphanedPin)
	{
		return nullptr;
	}

	// A variable can take the name of a removed one, whose pin an out of date node still has
	if (!GetVariablePin(*MacroIOPin))
	{
		return nullptr;
	}

	return MacroIOPin;
}


UEdGraphPin* UCustomizableObjectNodeMacroInstance::GetVariablePin(const UEdGraphPin& TunnelPin) const
{
	// Input Node contains output pins and output Node contains input pins
	EEdGraphPinDirection PinDirection = EEdGraphPinDirection::EGPD_Output;
	if (TunnelPin.Direction == EEdGraphPinDirection::EGPD_Output)
	{
		PinDirection = EEdGraphPinDirection::EGPD_Input;
	}

	UEdGraphPin* Pin = FindPin(TunnelPin.PinName, PinDirection);
	if (!Pin || !IsSameVariable(*Pin, TunnelPin))
	{
		return nullptr;
	}

	return Pin;
}


bool UCustomizableObjectNodeMacroInstance::IsSameVariable(const UEdGraphPin& InstancePin, const UEdGraphPin& TunnelPin) const
{
	const UCustomizableObjectNodePinData* InstanceNodePinData = GetPinData(InstancePin);
	const UCustomizableObjectNodeMacroInstancePinData* InstancePinData = Cast<UCustomizableObjectNodeMacroInstancePinData>(InstanceNodePinData);

	const UCustomizableObjectNodeTunnel* TunnelNode = CastChecked<UCustomizableObjectNodeTunnel>(TunnelPin.GetOwningNode());
	const UCustomizableObjectNodePinData* TunnelNodePinData = TunnelNode->GetPinData(TunnelPin);
	const UCustomizableObjectNodeTunnelPinData* TunnelPinData = Cast<UCustomizableObjectNodeTunnelPinData>(TunnelNodePinData);

	if (!InstancePinData || !TunnelPinData)
	{
		return true;
	}

	return InstancePinData->VariableId == TunnelPinData->VariableId;
}

#undef LOCTEXT_NAMESPACE
