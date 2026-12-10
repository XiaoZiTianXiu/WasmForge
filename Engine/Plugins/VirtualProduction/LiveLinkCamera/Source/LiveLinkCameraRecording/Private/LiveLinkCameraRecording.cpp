// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ISequencerModule.h"
#include "LiveLinkCameraControllerTrackEditor.h"
#include "Modules/ModuleManager.h"

LLM_DEFINE_TAG(LiveLinkCamera_LiveLinkCameraRecording);

class FLiveLinkCameraRecordingModule : public IModuleInterface
{
public:
	// IModuleInterface interface
	virtual void StartupModule() override
	{
		LLM_SCOPE_BYTAG(LiveLinkCamera_LiveLinkCameraRecording);

		ISequencerModule& SequencerModule = FModuleManager::LoadModuleChecked<ISequencerModule>("Sequencer");
		CreateLiveLinkCameraControllerTrackEditorHandle = SequencerModule.RegisterTrackEditor(FOnCreateTrackEditor::CreateStatic(&FLiveLinkCameraControllerTrackEditor::CreateTrackEditor));
	}

	virtual void ShutdownModule() override
	{
		LLM_SCOPE_BYTAG(LiveLinkCamera_LiveLinkCameraRecording);

		ISequencerModule* SequencerModule = FModuleManager::GetModulePtr<ISequencerModule>("Sequencer");
		if (SequencerModule != nullptr)
		{
			SequencerModule->UnRegisterTrackEditor(CreateLiveLinkCameraControllerTrackEditorHandle);
		}
	}

private:

	FDelegateHandle CreateLiveLinkCameraControllerTrackEditorHandle;
};

IMPLEMENT_MODULE(FLiveLinkCameraRecordingModule, LiveLinkCameraRecording);