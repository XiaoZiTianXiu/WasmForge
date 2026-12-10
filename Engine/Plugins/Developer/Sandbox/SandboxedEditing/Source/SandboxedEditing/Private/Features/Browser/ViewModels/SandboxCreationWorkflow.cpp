// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SandboxCreationWorkflow.h"

#include "Framework/Models/CreateSandboxArgs.h"
#include "Framework/Models/SandboxSystemModel.h"

namespace UE::SandboxedEditing
{
FSandboxCreationWorkflow::FSandboxCreationWorkflow(const TSharedRef<FSandboxSystemModel>& InModel, FSimpleDelegate InOnWorkflowEndedDelegate)
	: Model(InModel)
	, OnWorkflowEndedDelegate(MoveTemp(InOnWorkflowEndedDelegate))
{}

void FSandboxCreationWorkflow::Confirm()
{
	if (!CanConfirm())
	{
		return;
	}
	
	if (!Model->CreateNewSandbox(FCreateSandboxArgs(Name, Description)))
	{
		return;
	}
	
	OnWorkflowEndedDelegate.ExecuteIfBound();
}

void FSandboxCreationWorkflow::Cancel()
{
	OnWorkflowEndedDelegate.ExecuteIfBound();
}

bool FSandboxCreationWorkflow::CanConfirm(FText* OutReason) const
{
	return IsValidName(Name, OutReason) && Model->CanCreateNewSandbox(Name, OutReason);
}

void FSandboxCreationWorkflow::SetName(const FString& InNewName)
{
	Name = InNewName;
}

bool FSandboxCreationWorkflow::IsValidName(const FString& InName, FText* OutReason) const
{
	return Model->CanCreateNewSandbox(InName, OutReason);
}

void FSandboxCreationWorkflow::SetDescription(const FString& InNewDescription)
{
	Description = InNewDescription;
}
}
