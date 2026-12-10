// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"
#include "ISequencerModule.h"
#include "SequencerTrackBPEditor.h"
#include "CustomizableSequencerTracksStyle.h"

class FCustomizableSequencerTracksEditorModule : public IModuleInterface
{
	FDelegateHandle CustomTrackEditorHandle;

	virtual void StartupModule() override
	{
		ISequencerModule& SequencerModule = FModuleManager::Get().LoadModuleChecked<ISequencerModule>("Sequencer");
		CustomTrackEditorHandle = SequencerModule.RegisterTrackEditor(FOnCreateTrackEditor::CreateStatic(&FSequencerTrackBPEditor::CreateTrackEditor));

		FCustomizableSequencerTracksStyle::Get();
	}
	virtual void ShutdownModule() override
	{
		if (ISequencerModule* SequencerModule = FModuleManager::Get().GetModulePtr<ISequencerModule>("Sequencer"))
		{
			SequencerModule->UnRegisterTrackEditor(CustomTrackEditorHandle);
		}
	}
};

IMPLEMENT_MODULE(FCustomizableSequencerTracksEditorModule, CustomizableSequencerTracksEditor);


