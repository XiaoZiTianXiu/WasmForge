// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CustomizableObjectNodeFloatArithmeticOp.h"

#include "ScopedTransaction.h"
#include "EdGraph/EdGraphNode.h"
#include "Internationalization/Internationalization.h"
#include "MuCO/CustomizableObjectCustomVersion.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/RemapPins/CustomizableObjectNodeRemapPinsByPosition.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CustomizableObjectNodeFloatArithmeticOp)

class UCustomizableObjectNodeRemapPins;
struct FPropertyChangedEvent;

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


UCustomizableObjectNodeFloatArithmeticOp::UCustomizableObjectNodeFloatArithmeticOp()
	: Super()
{
	Operation = EFloatArithmeticOperation::E_Add;
}


void UCustomizableObjectNodeFloatArithmeticOp::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	const uint16 InputFloatPinReferencesCount = InputFloatPinReferences.Num();
	const uint16 PinsToSpawnCount = FMath::Max(MinInputPinCount, InputFloatPinReferencesCount);

	InputFloatPinReferences.Reset();
	for (uint16 FloatPinIndex = 0; FloatPinIndex < PinsToSpawnCount; ++FloatPinIndex)
	{
		UEdGraphPin* GeneratedPin = CreateFloatInputPin(FloatPinIndex);
		InputFloatPinReferences.Add(GeneratedPin);
	}

	// Output
	CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_Float, TEXT("Result"), LOCTEXT("Result", "Result"));
}


void UCustomizableObjectNodeFloatArithmeticOp::BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion)
{
	Super::BackwardsCompatibleFixup(CustomizableObjectCustomVersion);

	if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::FloatArithmeticOpMultipleInputs)
	{
		InputFloatPinReferences.Reserve(2);
		
		auto RenameLegacyPin = [](UEdGraphPin& LegacyPin, const int32 NewPinSuffix) -> void
		{
			const FName PinTypeName = UEdGraphSchema_CustomizableObject::GetPinCategoryName(UEdGraphSchema_CustomizableObject::PC_Float);
			const FText PinName = FText::Format(INVTEXT("{0} {1}"), FText::FromName(PinTypeName), NewPinSuffix);

			LegacyPin.PinName = *PinName.ToString();
			LegacyPin.PinFriendlyName = PinName;
		};
		
		// Locate and Rename Pin A
		{
			const FName LegacyPinName = TEXT("A");
			UEdGraphPin* LegacyPin = FindPin(LegacyPinName, EGPD_Input);
			check(LegacyPin);
			
			constexpr uint8 PinNameNumericalSuffix = 0;
			RenameLegacyPin(*LegacyPin, PinNameNumericalSuffix);

			InputFloatPinReferences.Add(LegacyPin);
		}
		
		// Locate and Rename Pin B
		{
			const FName LegacyPinName = TEXT("B");
			UEdGraphPin* LegacyPin = FindPin(LegacyPinName, EGPD_Input);
			check(LegacyPin);
			
			constexpr uint8 PinNameNumericalSuffix = 1;
			RenameLegacyPin(*LegacyPin, PinNameNumericalSuffix);

			InputFloatPinReferences.Add(LegacyPin);
		}
		
	}
}


EAddPinNodeButtonLocation UCustomizableObjectNodeFloatArithmeticOp::GetAddPinButtonNodeSide() const
{
	return EAddPinNodeButtonLocation::INPUT;
}


void UCustomizableObjectNodeFloatArithmeticOp::AddPinFromUI()
{
	Super::AddPinFromUI();

	FScopedTransaction Transaction(LOCTEXT("NodeFloatArithmeticOp_AddPinFromNodeUITransaction", "Add Pin from Node UI"));
	Modify();

	if (const UEdGraphPin* NewFloatInputPin = CreateFloatInputPin(InputFloatPinReferences.Num()))
	{
		InputFloatPinReferences.Add(NewFloatInputPin);
		GetGraph()->NotifyNodeChanged(this);
	}
}


bool UCustomizableObjectNodeFloatArithmeticOp::CanPinBeRemoved(const UEdGraphPin& Pin) const
{
	return IsInputFloatPin(Pin) && InputFloatPinReferences.Contains(&Pin) && InputFloatPinReferences.Num() > MinInputPinCount && !Pin.bOrphanedPin && !Pin.LinkedTo.Num();
}


bool UCustomizableObjectNodeFloatArithmeticOp::CustomRemovePin(UEdGraphPin& Pin)
{
	const FEdGraphPinReference InPinReference (&Pin);
	const bool bCouldRemovePin = Super::CustomRemovePin(Pin);
	if (bCouldRemovePin && InputFloatPinReferences.Remove(InPinReference))
	{
		check(IsInputFloatPin(Pin));
		ReconstructNode(CreateRemapPinsDefault());
	}
	return bCouldRemovePin;
}


bool UCustomizableObjectNodeFloatArithmeticOp::IsInputFloatPin(const UEdGraphPin& Pin) const
{
	return Pin.Direction == EEdGraphPinDirection::EGPD_Input && Pin.PinType.PinCategory == UEdGraphSchema_CustomizableObject::PC_Float;
}


UEdGraphPin* UCustomizableObjectNodeFloatArithmeticOp::CreateFloatInputPin(const uint16& Index)
{
	const FName PinTypeName = UEdGraphSchema_CustomizableObject::GetPinCategoryName(UEdGraphSchema_CustomizableObject::PC_Float);
	const FText PinName = FText::Format(INVTEXT("{0} {1}"), FText::FromName(PinTypeName), FText::AsNumber(Index));
	return CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_Float, *PinName.ToString(), PinName);
}


UCustomizableObjectNodeRemapPins* UCustomizableObjectNodeFloatArithmeticOp::CreateRemapPinsDefault() const
{
	return Super::CreateRemapPinsByPosition();
}


FText UCustomizableObjectNodeFloatArithmeticOp::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	if (TitleType == ENodeTitleType::ListView)
	{
		return LOCTEXT("Float_Arithmetic_Operation", "Float Arithmetic Operation");
	}

	const UEnum* EnumPtr = FindObject<UEnum>(nullptr, TEXT("/Script/CustomizableObjectEditor.EFloatArithmeticOperation"), EFindObjectFlags::ExactClass);

	if (!EnumPtr)
	{
		return FText::FromString(FString("Float Operation"));
	}
	
	const int32 Index = EnumPtr->GetIndexByValue((int32)Operation);
	const FText ArithmeticOpText = EnumPtr->GetDisplayNameTextByIndex(Index);
	
	return FText::Format(LOCTEXT("FloatArithmeticOp_NodeTitle", "{0} {1}"), UEdGraphSchema_CustomizableObject::GetPinCategoryFriendlyName(UEdGraphSchema_CustomizableObject::PC_Float), ArithmeticOpText);
}


FLinearColor UCustomizableObjectNodeFloatArithmeticOp::GetNodeTitleColor() const
{
	return UEdGraphSchema_CustomizableObject::GetPinTypeColor(UEdGraphSchema_CustomizableObject::PC_Float);
}


FText UCustomizableObjectNodeFloatArithmeticOp::GetTooltipText() const
{
	return LOCTEXT("Float_Arithmetic_Tooltip", "Perform an arithmetic operation between the input floats. The node applies the operation from the first input to the last input. With the inputs A, B and C the result is (A op B) op C.");
}


#undef LOCTEXT_NAMESPACE
