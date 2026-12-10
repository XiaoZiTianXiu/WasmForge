// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneStateGameplayEditorModule.h"
#include "ISceneStateBlueprintEditorModule.h"
#include "ISequencerModule.h"
#include "Modules/ModuleManager.h"
#include "SceneStateGameplayContextEditor.h"
#include "SceneStateSequencerSchema.h"

IMPLEMENT_MODULE(UE::SceneState::Editor::FGameplayEditorModule, SceneStateGameplayEditor)

namespace UE::SceneState::Editor
{

void FGameplayEditorModule::StartupModule()
{
	GameplayContextEditor = MakeShared<FGameplayContextEditor>();
	IBlueprintEditorModule::Get().RegisterContextEditor(GameplayContextEditor);

	SequencerSchema = MakeShared<FSequencerSchema>();
	ISequencerModule& SequencerModule = FModuleManager::LoadModuleChecked<ISequencerModule>("Sequencer");
	SequencerModule.RegisterObjectSchema(SequencerSchema);
}

void FGameplayEditorModule::ShutdownModule()
{
	if (IBlueprintEditorModule* BlueprintEditorModule = IBlueprintEditorModule::GetPtr())
	{
		BlueprintEditorModule->UnregisterContextEditor(GameplayContextEditor);
		GameplayContextEditor.Reset();
	}

	if (ISequencerModule* SequencerModule = FModuleManager::Get().GetModulePtr<ISequencerModule>("Sequencer"))
	{
		SequencerModule->UnregisterObjectSchema(SequencerSchema);
		SequencerSchema.Reset();
	}
}

} // UE::SceneState::Editor
