// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Variables/VariableScopeInputFixer.h"

#include "AnimNextRigVMAsset.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "Logging/TokenizedMessage.h"
#include "ScopedTransaction.h"
#include "UncookedOnlyUtils.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "Variables/UAFNativeInputVariables.h"
#include "Variables/UAFVariableScope.h"

#define LOCTEXT_NAMESPACE "UAFVariableScopeInputFixer"

namespace UE::UAF::UncookedOnly
{

void FVariableScopeInputFixer::AddFixToken(const TSharedRef<FTokenizedMessage>& InMessage, const FAnimNextVariableReference& InReference)
{
	// A native struct's scope comes from its base class, so there is nothing to fix in an asset
	if (const UScriptStruct* ProviderStruct = Cast<UScriptStruct>(InReference.GetObject()))
	{
		InMessage->AddToken(FTextToken::Create(FText::Format(
			LOCTEXT("DeriveFromNativeInputBase", "Derive '{0}' from FUAFNativeInputVariablesBase to make its members Input."),
			FText::FromName(ProviderStruct->GetFName()))));
		return;
	}

	const UUAFRigVMAsset* ProviderAsset = Cast<UUAFRigVMAsset>(InReference.GetObject());
	if (ProviderAsset == nullptr || InReference.GetName().IsNone())
	{
		return;
	}

	TSharedRef<FVariableScopeInputFixer> Fixer = MakeShared<FVariableScopeInputFixer>();
	Fixer->ProviderAssetPath = FSoftObjectPath(ProviderAsset);
	Fixer->VariableName = InReference.GetName();
	InMessage->AddToken(Fixer->CreateToken(FText::Format(
		LOCTEXT("ChangeScopeToInputFix", "Change the scope of '{0}' to Input in '{1}'"),
		FText::FromName(Fixer->VariableName), FText::FromString(ProviderAsset->GetName()))));
}

EFixApplicability FVariableScopeInputFixer::GetApplicability(int32 InFixIndex) const
{
	const UUAFRigVMAsset* ProviderAsset = Cast<UUAFRigVMAsset>(ProviderAssetPath.ResolveObject());
	if (ProviderAsset == nullptr)
	{
		// Unloaded: applying the fix loads and verifies
		return EFixApplicability::CanBeApplied;
	}

	const UUAFRigVMAssetEditorData* EditorData = FUtils::GetEditorData(ProviderAsset);
	const IUAFRigVMVariableInterface* Variable = Cast<IUAFRigVMVariableInterface>(EditorData->FindEntry(VariableName));
	if (Variable == nullptr || !EditorData->CanDeclareVariableScope(EUAFVariableScope::Input))
	{
		return EFixApplicability::DidNotApply;
	}

	return Variable->GetVariableScope() == EUAFVariableScope::Input
		? EFixApplicability::Applied
		: EFixApplicability::CanBeApplied;
}

FFixResult FVariableScopeInputFixer::ApplyFix(int32 InFixIndex)
{
	UUAFRigVMAsset* ProviderAsset = Cast<UUAFRigVMAsset>(ProviderAssetPath.TryLoad());
	if (ProviderAsset == nullptr)
	{
		return FFixResult::Failure(FText::Format(
			LOCTEXT("ProviderNotLoadable", "'{0}' could not be loaded."),
			FText::FromString(ProviderAssetPath.ToString())));
	}

	UUAFRigVMAssetEditorData* EditorData = FUtils::GetEditorData(ProviderAsset);
	IUAFRigVMVariableInterface* Variable = Cast<IUAFRigVMVariableInterface>(EditorData->FindEntry(VariableName));
	if (Variable == nullptr)
	{
		return FFixResult::Failure(FText::Format(
			LOCTEXT("VariableMissing", "'{0}' no longer declares a variable named '{1}'."),
			FText::FromString(ProviderAsset->GetName()), FText::FromName(VariableName)));
	}

	if (Variable->GetVariableScope() == EUAFVariableScope::Input)
	{
		return FFixResult::Success(FText::Format(
			LOCTEXT("AlreadyInput", "'{0}' is already Input scope. Recompile the Blueprint to clear the error."),
			FText::FromName(VariableName)));
	}

	FScopedTransaction Transaction(LOCTEXT("ChangeScopeToInputTransaction", "Change Variable Scope to Input"));
	if (!Variable->SetVariableScope(EUAFVariableScope::Input))
	{
		Transaction.Cancel();
		return FFixResult::Failure(FText::Format(
			LOCTEXT("ScopeChangeRefused", "The scope of '{0}' could not be changed - see the Output Log."),
			FText::FromName(VariableName)));
	}

	return FFixResult::Success(FText::Format(
		LOCTEXT("ScopeChanged", "'{0}' is now Input scope in '{1}'. Recompile the Blueprint to clear the error."),
		FText::FromName(VariableName), FText::FromString(ProviderAsset->GetName())));
}

} // namespace UE::UAF::UncookedOnly

#undef LOCTEXT_NAMESPACE
