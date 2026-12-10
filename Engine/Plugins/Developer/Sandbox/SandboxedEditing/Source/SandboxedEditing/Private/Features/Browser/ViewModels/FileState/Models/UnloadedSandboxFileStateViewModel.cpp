// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnloadedSandboxFileStateViewModel.h"

#include "Features/Browser/ViewModels/FileState/FileStateItemUtils.h"
#include "Types/GatheredFileChanges.h"

namespace UE::SandboxedEditing
{
FUnloadedSandboxFileStateViewModel::FUnloadedSandboxFileStateViewModel(
	const TSharedRef<FSandboxSystemModel>& InModel,
	const TSharedRef<FFilterFileStateViewModel>& InFilterViewModel,
	const TMap<FName, TSharedRef<IFileStateColumnBehavior>>& InColumns
	)
	: FStaticFileStateViewModel(InColumns, {}, InFilterViewModel)
	, Model(InModel)
{
	Model->OnLeaveSandbox().AddRaw(this, &FUnloadedSandboxFileStateViewModel::OnSandboxLeft);
}

FUnloadedSandboxFileStateViewModel::~FUnloadedSandboxFileStateViewModel()
{
	Model->OnLeaveSandbox().RemoveAll(this);
}

void FUnloadedSandboxFileStateViewModel::SetContent(const FString& InSandboxRoot)
{
	SelectedSandbox = InSandboxRoot;
	
	AllUnfilteredItems = MakeItemsFromFileChanges(
		Model->GatherFileChanges(InSandboxRoot)
		);
	NotifyItemsChanged();
}

void FUnloadedSandboxFileStateViewModel::ClearContent()
{
	SelectedSandbox.Reset();
	AllUnfilteredItems.Empty();
	NotifyItemsChanged();
}

void FUnloadedSandboxFileStateViewModel::OnSandboxLeft()
{
	if (SelectedSandbox)
	{
		SetContent(*SelectedSandbox);
	}
}
}
