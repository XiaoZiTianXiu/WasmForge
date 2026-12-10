// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SAvaPlaybackDetailsView.h"
#include "DetailsViewArgs.h"
#include "Modules/ModuleManager.h"
#include "Playback/AvaPlaybackGraphEditor.h"
#include "PropertyEditorModule.h"

void SAvaPlaybackDetailsView::Construct(const FArguments& InArgs, const TSharedPtr<FAvaPlaybackGraphEditor>& InPlaybackEditor)
{
	PlaybackEditorWeak = InPlaybackEditor;
	
	FPropertyEditorModule& PropertyEditorModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
	
	FDetailsViewArgs DetailsViewArgs;
	DetailsViewArgs.bAllowSearch = false;
	DetailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	
	DetailsView = PropertyEditorModule.CreateDetailView(DetailsViewArgs);

	InPlaybackEditor->OnPlaybackSelectionChanged.AddRaw(this, &SAvaPlaybackDetailsView::OnPlaybackNodeSelectionChanged);
	
	ChildSlot
	[
		DetailsView.ToSharedRef()
	];

	OnPlaybackNodeSelectionChanged({});
}

SAvaPlaybackDetailsView::~SAvaPlaybackDetailsView()
{
	if (TSharedPtr<FAvaPlaybackGraphEditor> PlaybackEditor = PlaybackEditorWeak.Pin())
	{
		PlaybackEditor->OnPlaybackSelectionChanged.RemoveAll(this);
	}
}

void SAvaPlaybackDetailsView::OnPlaybackNodeSelectionChanged(const TArray<UObject*>& InSelectedObjects)
{
	DetailsView->SetObjects(InSelectedObjects);
}
