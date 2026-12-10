// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Compilation/AnimNextRigVMAssetCompileContext.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "AnimNextRigVMAsset.h"
#include "UncookedOnlyUtils.h"
#include "UAFVariableNavigationRequest.h"
#include "UAFNavigationToken.h"
#include "Logging/TokenizedMessage.h"
#include "StructUtils/InstancedStruct.h"

#if WITH_EDITOR
void FAnimNextRigVMAssetCompileContext::Message(TSharedRef<FTokenizedMessage> InMessage) const
{
	check(OwningAssetEditorData);
	OwningAssetEditorData->HandleMessageFromCompiler(InMessage);	
}

void FAnimNextRigVMAssetCompileContext::Message(EMessageSeverity::Type Severity, UObject* Object, const FText& Message) const
{
	check(OwningAssetEditorData);
	OwningAssetEditorData->HandleReportFromCompiler(Severity, Object, Message.ToString());
}

void FAnimNextRigVMAssetCompileContext::EmitVariableDiagnostic(EMessageSeverity::Type InSeverity, const FUAFVariableId& InVariable, const FText& InMessage) const
{
	UUAFRigVMAsset* Asset = UE::UAF::UncookedOnly::FUtils::GetAsset<UUAFRigVMAsset>(OwningAssetEditorData);

	const TSharedRef<FTokenizedMessage> TokenizedMessage = FTokenizedMessage::Create(InSeverity);
	if (Asset != nullptr)
	{
		FUAFVariableNavigationRequest Request;
		Request.EntryGuid = InVariable.Guid;
		Request.VariableName = InVariable.Name;
		Request.NavigationObject = Asset;

		TokenizedMessage->AddToken(FUAFNavigationToken::Create(Asset, TInstancedStruct<FUAFVariableNavigationRequest>::Make(Request), FText::FromName(InVariable.Name)));
	}
	else
	{
		// Nothing to navigate to, so name the variable as plain text rather than offering a hyperlink that does nothing.
		TokenizedMessage->AddToken(FTextToken::Create(FText::FromName(InVariable.Name)));
	}

	TokenizedMessage->AddToken(FTextToken::Create(InMessage));
	Message(TokenizedMessage);
}
#endif // WITH_EDITOR
