// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RenameSandboxWorkflow.h"

#include "Framework/Models/SandboxInfo.h"
#include "Framework/Models/SandboxSystemModel.h"

namespace UE::SandboxedEditing
{
FRenameSandboxWorkflow::FRenameSandboxWorkflow(
	FString InRenamedRoot, 
	const TSharedRef<FSandboxSystemModel>& InModel,
	FSimpleDelegate InOnWorkflowEndedDelegate
	)
	: Model(InModel)
	, RenamedSandboxRoot(MoveTemp(InRenamedRoot))
	, InitialName(Model->GetSandboxInfo(RenamedSandboxRoot)->Name)
	, OnWorkflowEndedDelegate(MoveTemp(InOnWorkflowEndedDelegate))
{}

void FRenameSandboxWorkflow::Confirm()
{
	if (IsNameValid() && Model->RenameSandbox(RenamedSandboxRoot, NewName))
	{
		OnSandboxRenamedDelegate.Broadcast(InitialName, NewName);
		OnWorkflowEndedDelegate.ExecuteIfBound();
	}
}

void FRenameSandboxWorkflow::Cancel()
{
	OnWorkflowEndedDelegate.ExecuteIfBound();
}

bool FRenameSandboxWorkflow::IsNameValid(FText* OutErrorText) const
{
	if (!bHasChangedName)
	{
		return true;
	}
	
	return Model->CanRenameSandbox(RenamedSandboxRoot, NewName, OutErrorText);
}
}
