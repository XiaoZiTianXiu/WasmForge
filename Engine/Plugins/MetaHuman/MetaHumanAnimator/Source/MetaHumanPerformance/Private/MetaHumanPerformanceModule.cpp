// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanPerformanceModule.h"
#include "MetaHumanPerformance.h"
#include "MetaHumanPerformanceExportUtils.h"
#include "Customizations/MetaHumanPerformanceCustomizations.h"
#include "Customizations/MetaHumanSequenceExportCustomization.h"
#include "UI/MetaHumanPerformanceStyle.h"
#include "Sequencer/MetaHumanPerformanceMediaTrackEditor.h"
#include "Sequencer/MetaHumanPerformanceAudioTrackEditor.h"
#include "ISequencerModule.h"
#include "PropertyEditorModule.h"


void FMetaHumanPerformanceModule::StartupModule()
{
	FMetaHumanPerformanceStyle::Register();

	// Registers the MetaHumanPerformanceTrackEditor to be used in Sequencer
	ISequencerModule& SequencerModule = FModuleManager::Get().LoadModuleChecked<ISequencerModule>("Sequencer");
	MediaTrackEditorBindingHandle = SequencerModule.RegisterPropertyTrackEditor<FMetaHumanPerformanceMediaTrackEditor>();
	AudioTrackEditorBindingHandle = SequencerModule.RegisterPropertyTrackEditor<FMetaHumanPerformanceAudioTrackEditor>();

	FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	PerformanceClassName = UMetaHumanPerformance::StaticClass()->GetFName();
	ExportLevelSequenceCustomizationClassName = UMetaHumanPerformanceExportLevelSequenceSettings::StaticClass()->GetFName();
	PropertyEditorModule.RegisterCustomClassLayout(PerformanceClassName, FOnGetDetailCustomizationInstance::CreateStatic(&FMetaHumanPerformanceCustomization::MakeInstance));
	PropertyEditorModule.RegisterCustomClassLayout(ExportLevelSequenceCustomizationClassName, FOnGetDetailCustomizationInstance::CreateStatic(&FMetaHumanSequenceExportCustomization::MakeInstance));
}

void FMetaHumanPerformanceModule::ShutdownModule()
{
	// Unregisters the MetaHumanPerformanceTrackEditor from Sequencer
	if (ISequencerModule* SequencerModulePtr = FModuleManager::Get().GetModulePtr<ISequencerModule>("Sequencer"))
	{
		SequencerModulePtr->UnRegisterTrackEditor(MediaTrackEditorBindingHandle);
		SequencerModulePtr->UnRegisterTrackEditor(AudioTrackEditorBindingHandle);
	}

	if (FModuleManager::Get().IsModuleLoaded("PropertyEditor"))
	{
		FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		PropertyEditorModule.UnregisterCustomClassLayout(PerformanceClassName);
		PropertyEditorModule.UnregisterCustomClassLayout(ExportLevelSequenceCustomizationClassName);
		
	}

	FMetaHumanPerformanceStyle::Unregister();
}

IMPLEMENT_MODULE(FMetaHumanPerformanceModule, MetaHumanPerformance)