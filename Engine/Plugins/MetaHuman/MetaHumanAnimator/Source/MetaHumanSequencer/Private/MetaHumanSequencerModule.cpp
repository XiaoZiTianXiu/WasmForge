// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanSequencerModule.h"

#include "ISequencerModule.h"
#include "MetaHumanMediaTrackEditor.h"
#include "MetaHumanAudioTrackEditor.h"
#include "MetaHumanMovieSceneChannel.h"
#include "SequencerChannelInterface.h"
#include "ClipboardTypes.h"

void FMetaHumanSequencerModule::StartupModule()
{
	ISequencerModule& SequencerModule = FModuleManager::LoadModuleChecked<ISequencerModule>("Sequencer");
	MediaTrackEditorBindingHandle = SequencerModule.RegisterPropertyTrackEditor<FMetaHumanMediaTrackEditor>();
	AudioTrackEditorBindingHandle = SequencerModule.RegisterPropertyTrackEditor<FMetaHumanAudioTrackEditor>();

	SequencerModule.RegisterChannelInterface<FMetaHumanMovieSceneChannel>();
}

void FMetaHumanSequencerModule::ShutdownModule()
{
	if (ISequencerModule* SequencerModulePtr = FModuleManager::Get().GetModulePtr<ISequencerModule>("Sequencer"))
	{
		SequencerModulePtr->UnRegisterTrackEditor(MediaTrackEditorBindingHandle);
		SequencerModulePtr->UnRegisterTrackEditor(AudioTrackEditorBindingHandle);
	}
}

IMPLEMENT_MODULE(FMetaHumanSequencerModule, MetaHumanSequencer)
