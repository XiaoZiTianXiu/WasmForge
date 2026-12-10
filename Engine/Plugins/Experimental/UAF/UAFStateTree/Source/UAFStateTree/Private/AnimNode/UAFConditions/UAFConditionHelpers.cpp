// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFConditions/UAFConditionHelpers.h"

#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "StateTreeExecutionContext.h"

#if WITH_EDITOR
#include "StateTreeNodeDescriptionHelpers.h"
#include "UObject/Field.h"
#include "UObject/UnrealType.h"
#endif

#define LOCTEXT_NAMESPACE "UAFStateTreeConditions"

namespace UE::UAF::StateTree::ConditionHelpers
{

FUAFAssetInstance* GetVariablesOwner(FStateTreeExecutionContext& Context,
	const TStateTreeExternalDataHandle<FUAFStateTreeContext>& ContextHandle)
{
	FUAFStateTreeContext& ExecContext = Context.GetExternalData(ContextHandle);
	return ExecContext.GetVariablesOwner();
}

bool ApplyEqualityOperator(EUAFEqualityOperator Op, bool bMatch)
{
	return (Op == EUAFEqualityOperator::Equal) ? bMatch : !bMatch;
}

bool CompareWithTolerance(double Measured, double Comparand, double Tolerance,
	UE::StateTree::EComparisonOperator Op)
{
	switch (Op)
	{
	case UE::StateTree::EComparisonOperator::Equal:
		return FMath::Abs(Measured - Comparand) <= Tolerance;
	case UE::StateTree::EComparisonOperator::NotEqual:
		return FMath::Abs(Measured - Comparand) > Tolerance;
	case UE::StateTree::EComparisonOperator::Less:
		return Measured < Comparand + Tolerance;
	case UE::StateTree::EComparisonOperator::LessOrEqual:
		return Measured <= Comparand + Tolerance;
	case UE::StateTree::EComparisonOperator::Greater:
		return Measured > Comparand - Tolerance;
	case UE::StateTree::EComparisonOperator::GreaterOrEqual:
		return Measured >= Comparand - Tolerance;
	}

	return false;
}

#if WITH_EDITOR

EDataValidationResult ValidateRequireBindings(const FStateTreeNodeBase* Node,
	const UScriptStruct* NodeStruct, UE::StateTree::ICompileNodeContext& CompileContext)
{
	if (!Node || !NodeStruct)
	{
		return EDataValidationResult::NotValidated;
	}

	const UScriptStruct* BindableBaseStruct = FBindableValueBase::StaticStruct();
	EDataValidationResult Result = EDataValidationResult::Valid;

	for (TFieldIterator<FStructProperty> PropIt(NodeStruct); PropIt; ++PropIt)
	{
		const FStructProperty* StructProp = *PropIt;
		if (!StructProp->Struct || !StructProp->Struct->IsChildOf(BindableBaseStruct))
		{
			continue;
		}
		if (!StructProp->HasMetaData(TEXT("RequireBinding")))
		{
			continue;
		}

		const FBindableValueBase* Member = StructProp->ContainerPtrToValuePtr<FBindableValueBase>(Node);
		if (Member && !Member->HasBinding())
		{
			const FText Message = FText::FormatNamed(
				LOCTEXT("MissingRequiredBindingFmt",
					"'{Node}': property '{Property}' requires a variable or function binding but none is set."),
				TEXT("Node"), NodeStruct->GetDisplayNameText(),
				TEXT("Property"), StructProp->GetDisplayNameText());
			CompileContext.AddValidationError(Message);
			Result = EDataValidationResult::Invalid;
		}
	}

	return Result;
}

FText GetBindableDisplayText(const FBindableValueBase& Bindable, EStateTreeNodeFormatting Formatting,
	bool bRequireBinding)
{
	const FUAFPropertyBinding* Binding = Bindable.GetBinding();
	if (!Binding)
	{
		if (bRequireBinding)
		{
			if (Formatting == EStateTreeNodeFormatting::RichText)
			{
				return LOCTEXT("MissingBindingRich", "<b>MISSING BINDING</>");
			}
			return LOCTEXT("MissingBinding", "MISSING BINDING");
		}
		return FText::GetEmpty();
	}

	FString Name;
	if (Binding->SourceType == EUAFBindingSourceType::Function)
	{
#if WITH_EDITORONLY_DATA
		Name = Binding->FunctionCall.GetFunction().GetDisplayName();
#endif
	}
	else
	{
		Name = Binding->SourceVariable.GetName().ToString();
		if (Binding->SourceType == EUAFBindingSourceType::SubProperty
			&& Binding->SubPropertyPath.NumSegments() > 0)
		{
			for (const FPropertyBindingPathSegment& Segment : Binding->SubPropertyPath.GetSegments())
			{
				Name += TEXT(".") + Segment.GetName().ToString();
			}
		}
	}

	if (Name.IsEmpty())
	{
		return FText::GetEmpty();
	}

	if (Formatting == EStateTreeNodeFormatting::RichText)
	{
		return FText::FromString(FString::Printf(TEXT("<b>%ls</>"), *Name));
	}
	return FText::FromString(Name);
}

FText GetFloatDisplayText(const FBindableFloat& Bindable, EStateTreeNodeFormatting Formatting,
	bool bRequireBinding)
{
	FText Text = GetBindableDisplayText(Bindable, Formatting, bRequireBinding);
	if (!Text.IsEmpty())
	{
		return Text;
	}
	FNumberFormattingOptions Options;
	Options.MinimumFractionalDigits = 1;
	Options.MaximumFractionalDigits = 3;
	return FText::AsNumber(Bindable.GetConstantValue(), &Options);
}

FText GetDoubleDisplayText(const FBindableDouble& Bindable, EStateTreeNodeFormatting Formatting,
	bool bRequireBinding)
{
	FText Text = GetBindableDisplayText(Bindable, Formatting, bRequireBinding);
	if (!Text.IsEmpty())
	{
		return Text;
	}
	FNumberFormattingOptions Options;
	Options.MinimumFractionalDigits = 1;
	Options.MaximumFractionalDigits = 3;
	return FText::AsNumber(Bindable.GetConstantValue(), &Options);
}

FText GetInt64DisplayText(const FBindableInt64& Bindable, EStateTreeNodeFormatting Formatting,
	bool bRequireBinding)
{
	FText Text = GetBindableDisplayText(Bindable, Formatting, bRequireBinding);
	if (!Text.IsEmpty())
	{
		return Text;
	}
	return FText::AsNumber(Bindable.GetConstantValue());
}

FText GetEnumDisplayText(const FBindableEnum& Bindable, EStateTreeNodeFormatting Formatting,
	bool bRequireBinding)
{
	FText Text = GetBindableDisplayText(Bindable, Formatting, bRequireBinding);
	if (!Text.IsEmpty())
	{
		return Text;
	}
	if (const UEnum* EnumClass = Bindable.GetEnumClass())
	{
		return EnumClass->GetDisplayNameTextByValue(static_cast<int64>(Bindable.GetConstantValue()));
	}
	return FText::AsNumber(Bindable.GetConstantValue());
}

FText GetNameDisplayText(const FBindableName& Bindable, EStateTreeNodeFormatting Formatting,
	bool bRequireBinding)
{
	FText Text = GetBindableDisplayText(Bindable, Formatting, bRequireBinding);
	if (!Text.IsEmpty())
	{
		return Text;
	}
	const FName& ConstantName = Bindable.GetConstantValue();
	if (ConstantName.IsNone())
	{
		return LOCTEXT("None", "None");
	}
	return FText::FromName(ConstantName);
}

FText GetBoolDisplayText(const FBindableBool& Bindable, EStateTreeNodeFormatting Formatting,
	bool bRequireBinding)
{
	FText Text = GetBindableDisplayText(Bindable, Formatting, bRequireBinding);
	if (!Text.IsEmpty())
	{
		return Text;
	}
	return UE::StateTree::DescHelpers::GetBoolText(Bindable.GetConstantValue(), Formatting);
}

#endif // WITH_EDITOR

} // namespace UE::UAF::StateTree::ConditionHelpers

#undef LOCTEXT_NAMESPACE
