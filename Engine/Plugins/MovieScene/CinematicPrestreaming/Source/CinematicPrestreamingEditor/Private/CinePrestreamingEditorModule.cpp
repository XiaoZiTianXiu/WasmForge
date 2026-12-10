// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CinePrestreamingEditorModule.h"

#include "ISequencerModule.h"
#include "Modules/ModuleManager.h"
#include "TrackEditors/CinePrestreamingTrackEditor.h"

#define LOCTEXT_NAMESPACE "FCinePrestreamingEditorModule"

void FCinePrestreamingEditorModule::StartupModule()
{
	RegisterTrackEditors();
}

void FCinePrestreamingEditorModule::ShutdownModule()
{
	UnregisterTrackEditors();
}

void FCinePrestreamingEditorModule::RegisterTrackEditors()
{
	ISequencerModule& SequencerModule = FModuleManager::LoadModuleChecked<ISequencerModule>("Sequencer");
	CinePrestreamingCreateEditorHandle = SequencerModule.RegisterTrackEditor(FOnCreateTrackEditor::CreateStatic(&FCinePrestreamingTrackEditor::CreateTrackEditor));
}

void FCinePrestreamingEditorModule::UnregisterTrackEditors()
{
	ISequencerModule* SequencerModule = FModuleManager::GetModulePtr<ISequencerModule>("Sequencer");
	if (SequencerModule)
	{
		SequencerModule->UnRegisterTrackEditor(CinePrestreamingCreateEditorHandle);
	}
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FCinePrestreamingEditorModule, CinematicPrestreamingEditor)