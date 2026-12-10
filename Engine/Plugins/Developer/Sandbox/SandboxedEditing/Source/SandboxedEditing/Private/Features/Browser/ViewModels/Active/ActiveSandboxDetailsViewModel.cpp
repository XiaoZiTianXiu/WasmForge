// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ActiveSandboxDetailsViewModel.h"

#include "Features/Browser/ViewModels/Leaving/LeaveSandboxViewModel.h"
#include "Framework/Models/SandboxSystemModel.h"

namespace UE::SandboxedEditing
{
FActiveSandboxDetailsViewModel::FActiveSandboxDetailsViewModel(
	const TSharedRef<FSandboxSystemModel>& InModel, 
	const TSharedRef<FLeaveSandboxViewModel>& InLeaveSandboxViewModel
	)
	: Model(InModel)
	, LeaveSandboxViewModel(InLeaveSandboxViewModel)
{}

void FActiveSandboxDetailsViewModel::LeaveSandbox()
{
	LeaveSandboxViewModel->LeaveSandbox();
}

bool FActiveSandboxDetailsViewModel::CanLeaveSandbox(FText* OutReason) const
{
	return LeaveSandboxViewModel->CanLeaveSandbox(OutReason);
}

FString FActiveSandboxDetailsViewModel::GetSandboxName() const
{
	return Model->GetActiveSandboxName();
}

FString FActiveSandboxDetailsViewModel::GetSandboxPath() const
{
	return Model->GetActiveSandboxPath();
}
}
