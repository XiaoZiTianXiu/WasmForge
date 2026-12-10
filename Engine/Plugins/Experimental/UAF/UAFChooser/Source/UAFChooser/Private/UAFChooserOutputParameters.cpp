// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFChooserOutputParameters.h"
#include "ChooserParameterUtils.h"
#include "GameplayTagContainer.h"
#include "UAFAssetInstance.h"
#include "Param/ParamType.h"
#if WITH_EDITOR
#include "BindingPropertyUtils.h"
#endif

namespace UE::UAF::Private
{

bool OutputHasErrors(const FBindableOutputBase& Output, const UScriptStruct* Type, FText& Message)
{
#if WITH_EDITOR
	if (const FUAFOutputPropertyBinding* Binding = Output.GetBinding())
	{
		// An enum or struct output without its class can never write.
		const FAnimNextParamType OutputType = FBindableOutputBase::GetBindableOutputType(Type, &Output);
		if (!OutputType.IsValid())
		{
			Message = UncookedOnly::BindingPropertyUtils::Validation::ResultToText(UncookedOnly::EBindingValidationResult::VariableIncompatible);
			return true;
		}
		const UncookedOnly::EBindingValidationResult Result =
			UncookedOnly::BindingPropertyUtils::Validation::ValidateOutputPropertyBinding(*Binding, OutputType, nullptr);
		if (Result != UncookedOnly::EBindingValidationResult::Valid)
		{
			Message = UncookedOnly::BindingPropertyUtils::Validation::ResultToText(Result);
			return true;
		}
	}
#endif
	return false;
}

FText OutputLabel(const FBindableOutputBase& Output, bool bContainer)
{
	const FUAFOutputPropertyBinding* Binding = Output.GetBinding();
	if (!Binding)
	{
		return FText::GetEmpty();
	}
	if (bContainer)
	{
		return FText::FromString(Binding->TargetVariable.GetObject().GetName());
	}
	FString Name = Binding->TargetVariable.GetName().ToString();
	if (Binding->SubPropertyPath.NumSegments())
	{
		Name += TEXT(".") + Binding->SubPropertyPath.ToString();
	}
	return FText::FromString(Name);
}
} // namespace UE::UAF::Private

bool FUAFBoolOutputParameter::SetValue(FChooserEvaluationContext& Context, bool Value) const
{
	return Output.SetValue(UE::UAF::Private::GetFirstUAFAssetInstance(Context), Value);
}

void FUAFBoolOutputParameter::GetDisplayName(FText& OutName) const
{
	OutName = UE::UAF::Private::OutputLabel(Output, false);
}

void FUAFBoolOutputParameter::GetContainerName(IHasContextClass* Owner, FText& OutName) const
{
	OutName = UE::UAF::Private::OutputLabel(Output, true);
}

bool FUAFBoolOutputParameter::HasCompileErrors(FText& OutMessage) const
{
	return UE::UAF::Private::OutputHasErrors(Output, FBindableOutputBool::StaticStruct(), OutMessage);
}

bool FUAFFloatOutputParameter::SetValue(FChooserEvaluationContext& Context, double Value) const
{
	return Output.SetValue(UE::UAF::Private::GetFirstUAFAssetInstance(Context), Value);
}

void FUAFFloatOutputParameter::GetDisplayName(FText& OutName) const
{
	OutName = UE::UAF::Private::OutputLabel(Output, false);
}

void FUAFFloatOutputParameter::GetContainerName(IHasContextClass* Owner, FText& OutName) const
{
	OutName = UE::UAF::Private::OutputLabel(Output, true);
}

bool FUAFFloatOutputParameter::HasCompileErrors(FText& OutMessage) const
{
	return UE::UAF::Private::OutputHasErrors(Output, FBindableOutputDouble::StaticStruct(), OutMessage);
}

bool FUAFNameOutputParameter::SetValue(FChooserEvaluationContext& Context, const FName& Value) const
{
	return Output.SetValue(UE::UAF::Private::GetFirstUAFAssetInstance(Context), Value);
}

void FUAFNameOutputParameter::GetDisplayName(FText& OutName) const
{
	OutName = UE::UAF::Private::OutputLabel(Output, false);
}

void FUAFNameOutputParameter::GetContainerName(IHasContextClass* Owner, FText& OutName) const
{
	OutName = UE::UAF::Private::OutputLabel(Output, true);
}

bool FUAFNameOutputParameter::HasCompileErrors(FText& OutMessage) const
{
	return UE::UAF::Private::OutputHasErrors(Output, FBindableOutputName::StaticStruct(), OutMessage);
}

bool FUAFEnumOutputParameter::SetValue(FChooserEvaluationContext& Context, uint8 Value) const
{
	return Output.SetValue(UE::UAF::Private::GetFirstUAFAssetInstance(Context), Value);
}

void FUAFEnumOutputParameter::GetDisplayName(FText& OutName) const
{
	OutName = UE::UAF::Private::OutputLabel(Output, false);
}

void FUAFEnumOutputParameter::GetContainerName(IHasContextClass* Owner, FText& OutName) const
{
	OutName = UE::UAF::Private::OutputLabel(Output, true);
}

bool FUAFEnumOutputParameter::HasCompileErrors(FText& OutMessage) const
{
	return UE::UAF::Private::OutputHasErrors(Output, FBindableOutputEnum::StaticStruct(), OutMessage);
}

bool FUAFObjectOutputParameter::SetValue(FChooserEvaluationContext& Context, UObject* Value) const
{
	return Output.SetValue(UE::UAF::Private::GetFirstUAFAssetInstance(Context), Value);
}

void FUAFObjectOutputParameter::GetDisplayName(FText& OutName) const
{
	OutName = UE::UAF::Private::OutputLabel(Output, false);
}

void FUAFObjectOutputParameter::GetContainerName(IHasContextClass* Owner, FText& OutName) const
{
	OutName = UE::UAF::Private::OutputLabel(Output, true);
}

bool FUAFObjectOutputParameter::HasCompileErrors(FText& OutMessage) const
{
	return UE::UAF::Private::OutputHasErrors(Output, FBindableOutputObject::StaticStruct(), OutMessage);
}

bool FUAFObjectOutputParameter::SetValue(FChooserEvaluationContext& Context, const FSoftObjectPath& Value) const
{
	return SetValue(Context, Value.ResolveObject());
}

FUAFGameplayTagOutputParameter::FUAFGameplayTagOutputParameter()
	: Output(FGameplayTagContainer::StaticStruct())
{
}

bool FUAFGameplayTagOutputParameter::SetValue(FChooserEvaluationContext& Context, const FGameplayTagContainer& Value) const
{
	return Output.SetValue(UE::UAF::Private::GetFirstUAFAssetInstance(Context), Value);
}

void FUAFGameplayTagOutputParameter::GetDisplayName(FText& OutName) const
{
	OutName = UE::UAF::Private::OutputLabel(Output, false);
}

void FUAFGameplayTagOutputParameter::GetContainerName(IHasContextClass* Owner, FText& OutName) const
{
	OutName = UE::UAF::Private::OutputLabel(Output, true);
}

bool FUAFGameplayTagOutputParameter::HasCompileErrors(FText& OutMessage) const
{
	return UE::UAF::Private::OutputHasErrors(Output, FBindableOutputStruct::StaticStruct(), OutMessage);
}
