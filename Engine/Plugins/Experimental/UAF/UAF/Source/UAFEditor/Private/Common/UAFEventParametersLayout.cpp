// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Common/UAFEventParametersLayout.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "EditorUtils.h"
#include "IDetailChildrenBuilder.h"
#include "PropertyBagDetails.h"
#include "PropertyCustomizationHelpers.h"
#include "RigVMFunctions/Execution/RigVMFunction_UserDefinedEvent.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/RigVMPin.h"
#include "SPinTypeSelector.h"
#include "UncookedOnlyUtils.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "UAFEventParametersLayout"

namespace UE::UAF::Editor
{

namespace Private
{
	// Stable attach name, so a recompile or reload finds the same trait
	static FName GetEventParametersTraitName()
	{
		static const FName TraitName(TEXT("EventParameters"));
		return TraitName;
	}
}

FEventParametersLayout::FEventParametersLayout(URigVMNode* InModelNode, URigVMController* InController)
	: WeakModelNode(InModelNode)
	, WeakController(InController)
{
}

bool FEventParametersLayout::IsEventNode(const URigVMNode* InNode)
{
	const URigVMUnitNode* UnitNode = Cast<URigVMUnitNode>(InNode);
	return UnitNode != nullptr && UnitNode->GetScriptStruct() == FRigVMFunction_UserDefinedEvent::StaticStruct();
}

void FEventParametersLayout::AddCategory(IDetailLayoutBuilder& InDetailBuilder, URigVMNode* InModelNode, URigVMController* InController)
{
	const TSharedRef<FEventParametersLayout> Layout = MakeShared<FEventParametersLayout>(InModelNode, InController);

	IDetailCategoryBuilder& Category = InDetailBuilder.EditCategory("EventInputs", LOCTEXT("EventInputsCategory", "Inputs"), ECategoryPriority::Important);
	Category.AddCustomBuilder(Layout);

	Category.HeaderContent(
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.HAlign(HAlign_Right)
		[
			SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "SimpleButton")
			.ContentPadding(FMargin(10.0f, 0.0f))
			.HAlign(HAlign_Right)
			.VAlign(VAlign_Center)
			.ToolTipText(LOCTEXT("AddEventInputTooltip", "Create a new input parameter. Callers pass its value through RunEventByName_ThreadUnsafe."))
			.OnClicked_Lambda([Layout]()
			{
				Layout->AddParameter();
				return FReply::Handled();
			})
			[
				SNew(SImage)
				.Image(FAppStyle::Get().GetBrush("Icons.PlusCircle"))
				.ColorAndOpacity(FSlateColor::UseForeground())
			]
		]);
}

void FEventParametersLayout::GenerateChildContent(IDetailChildrenBuilder& ChildrenBuilder)
{
	TArray<FUAFEventParameterInfo> Parameters;
	ReadParameters(Parameters);

	if (Parameters.IsEmpty())
	{
		ChildrenBuilder.AddCustomRow(FText::GetEmpty()).WholeRowContent()
		[
			SNew(STextBlock)
			.Text(LOCTEXT("NoEventInputs", "Please press the + icon above to add parameters"))
			.Font(IDetailLayoutBuilder::GetDetailFont())
		];
		return;
	}

	const TWeakPtr<FEventParametersLayout> WeakThis = AsShared();

	for (int32 ParameterIndex = 0; ParameterIndex < Parameters.Num(); ++ParameterIndex)
	{
		const FUAFEventParameterInfo& Parameter = Parameters[ParameterIndex];

		ChildrenBuilder.AddCustomRow(FText::FromName(Parameter.Name))
		.NameContent()
		.HAlign(HAlign_Fill)
		[
			SNew(SEditableTextBox)
			.Text(FText::FromName(Parameter.Name))
			.Font(IDetailLayoutBuilder::GetDetailFont())
			.OnVerifyTextChanged_Lambda([WeakThis, ParameterIndex](const FText& InNewText, FText& OutErrorMessage)
			{
				if (!FUtils::IsValidParameterNameString(InNewText.ToString(), OutErrorMessage))
				{
					return false;
				}

				const TSharedPtr<FEventParametersLayout> This = WeakThis.Pin();
				if (This.IsValid() && !This->IsNameAvailable(*InNewText.ToString(), ParameterIndex))
				{
					OutErrorMessage = LOCTEXT("EventInputNameInUse", "Another parameter already has this name");
					return false;
				}
				return true;
			})
			.OnTextCommitted_Lambda([WeakThis, ParameterIndex](const FText& InNewText, ETextCommit::Type InCommitType)
			{
				if (InCommitType == ETextCommit::OnEnter || InCommitType == ETextCommit::OnUserMovedFocus)
				{
					if (const TSharedPtr<FEventParametersLayout> This = WeakThis.Pin())
					{
						This->RenameParameter(ParameterIndex, *InNewText.ToString());
					}
				}
			})
		]
		.ValueContent()
		.MaxDesiredWidth(980.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			.AutoWidth()
			[
				SNew(SPinTypeSelector, FGetPinTypeTree::CreateStatic(&FUtils::GetFilteredVariableTypeTree))
				.TargetPinType_Lambda([Type = Parameter.Type]()
				{
					return UncookedOnly::FUtils::GetPinTypeFromParamType(Type);
				})
				.OnPinTypeChanged_Lambda([WeakThis, ParameterIndex](const FEdGraphPinType& InPinType)
				{
					const FAnimNextParamType NewType = UncookedOnly::FUtils::GetParamTypeFromPinType(InPinType);
					if (NewType.IsValid())
					{
						if (const TSharedPtr<FEventParametersLayout> This = WeakThis.Pin())
						{
							This->ChangeParameterType(ParameterIndex, NewType);
						}
					}
				})
				.Schema(GetDefault<UPropertyBagSchema>())
				.bAllowArrays(true)
				.TypeTreeFilter(ETypeTreeFilter::None)
				.Font(IDetailLayoutBuilder::GetDetailFont())
			]
			+ SHorizontalBox::Slot()
			.HAlign(HAlign_Right)
			.VAlign(VAlign_Center)
			.Padding(10.0f, 0.0f, 0.0f, 0.0f)
			.AutoWidth()
			[
				PropertyCustomizationHelpers::MakeDeleteButton(
					FSimpleDelegate::CreateLambda([WeakThis, ParameterIndex]()
					{
						if (const TSharedPtr<FEventParametersLayout> This = WeakThis.Pin())
						{
							This->RemoveParameter(ParameterIndex);
						}
					}),
					LOCTEXT("RemoveEventInputTooltip", "Remove this parameter."))
			]
		];
	}
}

bool FEventParametersLayout::ReadParameters(TArray<FUAFEventParameterInfo>& OutParameters) const
{
	OutParameters.Reset();

	const URigVMNode* ModelNode = WeakModelNode.Get();
	if (ModelNode == nullptr)
	{
		return false;
	}

	const URigVMPin* TraitPin = ModelNode->FindPin(Private::GetEventParametersTraitName().ToString());
	if (TraitPin == nullptr)
	{
		// No trait yet, which is the same as no parameters
		return true;
	}

	if (!TraitPin->IsTraitPin() || TraitPin->GetScriptStruct() != FRigVMTrait_UAFEventParameters::StaticStruct())
	{
		return false;
	}

	FRigVMTrait_UAFEventParameters Trait;
	const FString DefaultValue = TraitPin->GetDefaultValue();
	if (!DefaultValue.IsEmpty())
	{
		FRigVMPinDefaultValueImportErrorContext ErrorPipe;
		FRigVMTrait_UAFEventParameters::StaticStruct()->ImportText(*DefaultValue, &Trait, nullptr, PPF_SerializedAsImportText, &ErrorPipe, FRigVMTrait_UAFEventParameters::StaticStruct()->GetName());
		if (ErrorPipe.NumErrors > 0)
		{
			return false;
		}
	}

	OutParameters = MoveTemp(Trait.Parameters);
	return true;
}

void FEventParametersLayout::WriteParameters(const TArray<FUAFEventParameterInfo>& InParameters)
{
	URigVMNode* ModelNode = WeakModelNode.Get();
	URigVMController* Controller = WeakController.Get();
	if (ModelNode == nullptr || Controller == nullptr)
	{
		return;
	}

	FRigVMTrait_UAFEventParameters Trait;
	Trait.Parameters = InParameters;
	FString TraitValue;
	FRigVMTrait_UAFEventParameters::StaticStruct()->ExportText(TraitValue, &Trait, nullptr, nullptr, PPF_None, nullptr);

	const URigVMPin* TraitPin = ModelNode->FindPin(Private::GetEventParametersTraitName().ToString());
	const bool bHasTrait = TraitPin != nullptr && TraitPin->IsTraitPin();

	// One undo step, and one recompile, for the whole edit
	Controller->OpenUndoBracket(TEXT("Edit Event Inputs"));
	{
		FRigVMControllerCompileBracketScope CompileScope(Controller);

		if (InParameters.IsEmpty())
		{
			if (bHasTrait)
			{
				Controller->RemoveTrait(ModelNode->GetFName(), Private::GetEventParametersTraitName(), true, true);
			}
		}
		else if (!bHasTrait)
		{
			Controller->AddTrait(ModelNode->GetFName(), *FRigVMTrait_UAFEventParameters::StaticStruct()->GetPathName(), Private::GetEventParametersTraitName(), TraitValue, INDEX_NONE, true, true);
		}
		else
		{
			Controller->SetPinDefaultValue(TraitPin->GetPinPath(), TraitValue);
			Controller->RepopulatePinsOnNode(ModelNode);
		}
	}
	Controller->CloseUndoBracket();

	OnRebuildChildren.ExecuteIfBound();
}

void FEventParametersLayout::AddParameter()
{
	// An unreadable trait would read as empty, and writing the new parameter back would discard what it declared
	TArray<FUAFEventParameterInfo> Parameters;
	if (!ReadParameters(Parameters))
	{
		return;
	}

	static const FName BaseName(TEXT("Parameter"));
	FName NewName = BaseName;
	for (int32 Suffix = 1; !IsNameAvailable(NewName, INDEX_NONE); ++Suffix)
	{
		NewName = *FString::Printf(TEXT("%s_%d"), *BaseName.ToString(), Suffix);
	}

	Parameters.Emplace(NewName, FAnimNextParamType(FAnimNextParamType::EValueType::Bool));
	WriteParameters(Parameters);
}

void FEventParametersLayout::RemoveParameter(int32 InParameterIndex)
{
	TArray<FUAFEventParameterInfo> Parameters;
	if (ReadParameters(Parameters) && Parameters.IsValidIndex(InParameterIndex))
	{
		Parameters.RemoveAt(InParameterIndex);
		WriteParameters(Parameters);
	}
}

void FEventParametersLayout::RenameParameter(int32 InParameterIndex, FName InNewName)
{
	TArray<FUAFEventParameterInfo> Parameters;
	if (ReadParameters(Parameters) && Parameters.IsValidIndex(InParameterIndex) && Parameters[InParameterIndex].Name != InNewName)
	{
		Parameters[InParameterIndex].Name = InNewName;
		WriteParameters(Parameters);
	}
}

void FEventParametersLayout::ChangeParameterType(int32 InParameterIndex, const FAnimNextParamType& InNewType)
{
	TArray<FUAFEventParameterInfo> Parameters;
	if (ReadParameters(Parameters) && Parameters.IsValidIndex(InParameterIndex) && Parameters[InParameterIndex].Type != InNewType)
	{
		Parameters[InParameterIndex].Type = InNewType;
		WriteParameters(Parameters);
	}
}

bool FEventParametersLayout::IsNameAvailable(FName InName, int32 InParameterIndex) const
{
	TArray<FUAFEventParameterInfo> Parameters;
	ReadParameters(Parameters);

	for (int32 ParameterIndex = 0; ParameterIndex < Parameters.Num(); ++ParameterIndex)
	{
		if (ParameterIndex != InParameterIndex && Parameters[ParameterIndex].Name == InName)
		{
			return false;
		}
	}
	return true;
}

}

#undef LOCTEXT_NAMESPACE
