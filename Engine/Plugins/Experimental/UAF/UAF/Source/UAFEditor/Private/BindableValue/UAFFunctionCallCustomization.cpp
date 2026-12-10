// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BindableValue/UAFFunctionCallCustomization.h"

#include "AnimNextFunctionReferenceDetails.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFFunctionCall.h"
#include "BindingPropertyUtils.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "IDetailChildrenBuilder.h"
#include "IDetailPropertyRow.h"
#include "IPropertyUtilities.h"
#include "PropertyCustomizationHelpers.h"
#include "PropertyHandle.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "ScopedTransaction.h"
#include "UncookedOnlyUtils.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "UAFFunctionCallCustomization"

namespace UE::UAF::Editor
{

namespace
{
// The call every selected object holds, or null when they hold different calls or none holds one.
const FUAFFunctionCall* FindCommonCall(const IPropertyHandle& InCallHandle)
{
	const FUAFFunctionCall* CommonCall = nullptr;
	bool bAllCallsSame = true;
	InCallHandle.EnumerateConstRawData([&CommonCall, &bAllCallsSame](const void* InRawData, const int32, const int32)
	{
		const FUAFFunctionCall* Call = static_cast<const FUAFFunctionCall*>(InRawData);
		if (Call == nullptr)
		{
			return true;
		}

		if (CommonCall == nullptr)
		{
			CommonCall = Call;
			return true;
		}

		bAllCallsSame = *CommonCall == *Call;
		return bAllCallsSame;
	});
	return bAllCallsSame ? CommonCall : nullptr;
}

// Whether any selected call has arguments that compiling rejects for not matching its function's inputs, which Update Arguments fixes.
// A function that can't be found keeps its arguments, and an input with no bindable type can't get one, so updating would fix neither.
bool AreAnyArgumentsOutOfDate(const IPropertyHandle& InCallHandle)
{
	bool bOutOfDate = false;
	InCallHandle.EnumerateConstRawData([&bOutOfDate](const void* InRawData, const int32, const int32)
	{
		if (const FUAFFunctionCall* Call = static_cast<const FUAFFunctionCall*>(InRawData))
		{
			bOutOfDate = UncookedOnly::BindingPropertyUtils::Validation::ValidateFunctionCall(*Call, /*InUsingAsset=*/nullptr) == UncookedOnly::EBindingValidationResult::FunctionArgumentsInvalid;
		}
		return !bOutOfDate;
	});
	return bOutOfDate;
}
}

void FUAFFunctionCallCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& InHeaderRow, IPropertyTypeCustomizationUtils& InCustomizationUtils)
{
	PropertyHandle = InPropertyHandle;
	PropertyUtilities = InCustomizationUtils.GetPropertyUtilities();
	ArgumentsHandle = InPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FUAFFunctionCall, Arguments));
	const TSharedPtr<IPropertyHandle> FunctionHandle = InPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FUAFFunctionCall, Function));
	if (!FunctionHandle.IsValid() || !ArgumentsHandle.IsValid())
	{
		return;
	}

	FunctionHandle->SetOnPropertyValueChanged(FSimpleDelegate::CreateSP(this, &FUAFFunctionCallCustomization::RegenerateArguments));

	FunctionCustomization = MakeShared<FAnimNextFunctionReferenceDetails>();
	FunctionCustomization->CustomizeHeader(FunctionHandle.ToSharedRef(), InHeaderRow, InCustomizationUtils);

	// The picker would otherwise name the row after the reference inside the call.
	InHeaderRow.NameContent()
	[
		InPropertyHandle->CreatePropertyNameWidget()
	];
}

void FUAFFunctionCallCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle, IDetailChildrenBuilder& InChildBuilder, IPropertyTypeCustomizationUtils& InCustomizationUtils)
{
	if (!ArgumentsHandle.IsValid())
	{
		return;
	}

	const bool bArgumentsOutOfDate = AreAnyArgumentsOutOfDate(*InPropertyHandle);
	if (bArgumentsOutOfDate)
	{
		InChildBuilder.AddCustomRow(LOCTEXT("UpdateArgumentsSearch", "Update Arguments"))
		.NameContent()
		[
			SNew(STextBlock)
			.Font(IDetailLayoutBuilder::GetDetailFont())
			.Text(LOCTEXT("ArgumentsOutOfDate", "Arguments out of date"))
		]
		.ValueContent()
		[
			SNew(SButton)
			.Text(LOCTEXT("UpdateArguments", "Update Arguments"))
			.ToolTipText(LOCTEXT("UpdateArgumentsTooltip", "Match the current signature. Keep existing values where possible."))
			.OnClicked(FOnClicked::CreateSP(this, &FUAFFunctionCallCustomization::HandleUpdateArgumentsClicked))
		];
	}

	// Inside an instanced struct, the property editor only lists an array's elements when the array is the same in every selected object.
	const FUAFFunctionCall* CommonCall = FindCommonCall(*InPropertyHandle);
	if (CommonCall != nullptr && !CommonCall->GetArguments().IsEmpty())
	{
		AddArgumentRows(InPropertyHandle, *CommonCall, !bArgumentsOutOfDate, InChildBuilder);
	}
}

void FUAFFunctionCallCustomization::AddArgumentRows(const TSharedRef<IPropertyHandle>& InCallHandle, const FUAFFunctionCall& InCall, bool bInIsEnabled, IDetailChildrenBuilder& InChildBuilder)
{
	const TSharedPtr<IPropertyHandle> CallArgumentsHandle = InCallHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FUAFFunctionCall, Arguments));
	if (!CallArgumentsHandle.IsValid())
	{
		return;
	}

	TArray<FName> InputNames;
	const FRigVMGraphFunctionHeader Header = UncookedOnly::FUtils::ResolveFunctionHeader(InCall.GetFunction());
	for (const FRigVMGraphFunctionArgument& Argument : Header.Arguments)
	{
		if (UncookedOnly::BindingPropertyUtils::IsCallerSuppliedInput(Argument))
		{
			InputNames.Add(Argument.Name);
		}
	}

	TArray<FText> ArgumentLabels;
	for (const FUAFFunctionArgument& Argument : InCall.GetArguments())
	{
		ArgumentLabels.Add(InputNames.Contains(Argument.GetName())
			? FText::FromName(Argument.GetName())
			: FText::Format(LOCTEXT("UnmatchedArgument", "{0} (removed)"), FText::FromName(Argument.GetName())));
	}

	TSharedRef<FDetailArrayBuilder> ArgumentsBuilder = MakeShared<FDetailArrayBuilder>(CallArgumentsHandle.ToSharedRef(), /*InGenerateHeader=*/false);
	ArgumentsBuilder->OnGenerateArrayElementWidget(FOnGenerateArrayElementWidget::CreateLambda(
		[ArgumentLabels = MoveTemp(ArgumentLabels), bInIsEnabled](TSharedRef<IPropertyHandle> InArgumentHandle, int32 InArgumentIndex, IDetailChildrenBuilder& InChildrenBuilder)
		{
			if (ArgumentLabels.IsValidIndex(InArgumentIndex))
			{
				InArgumentHandle->SetPropertyDisplayName(ArgumentLabels[InArgumentIndex]);
			}
			InChildrenBuilder.AddProperty(InArgumentHandle).IsEnabled(bInIsEnabled);
		}));
	InChildBuilder.AddCustomBuilder(ArgumentsBuilder);
}

void FUAFFunctionCallCustomization::RegenerateArguments()
{
	if (!PropertyHandle.IsValid() || !ArgumentsHandle.IsValid())
	{
		return;
	}

	ArgumentsHandle->NotifyPreChange();
	PropertyHandle->EnumerateRawData([](void* InRawData, const int32, const int32)
	{
		if (InRawData != nullptr)
		{
			UncookedOnly::BindingPropertyUtils::RegenerateFunctionArguments(*static_cast<FUAFFunctionCall*>(InRawData));
		}
		return true;
	});
	ArgumentsHandle->NotifyPostChange(EPropertyChangeType::ValueSet);

	if (PropertyUtilities.IsValid())
	{
		PropertyUtilities->RequestForceRefresh();
	}
}

FReply FUAFFunctionCallCustomization::HandleUpdateArgumentsClicked()
{
	const FScopedTransaction Transaction(LOCTEXT("UpdateArgumentsTransaction", "Update Function Arguments"));
	RegenerateArguments();
	return FReply::Handled();
}

} // namespace UE::UAF::Editor

#undef LOCTEXT_NAMESPACE
