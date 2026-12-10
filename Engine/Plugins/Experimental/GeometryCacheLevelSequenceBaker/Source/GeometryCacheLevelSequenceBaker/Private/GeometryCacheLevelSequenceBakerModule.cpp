// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GeometryCacheLevelSequenceBakerModule.h"

#include "FGeometryCacheLevelSequenceBakerCustomization.h"
#include "GeometryCacheLevelSequenceBaker.h"
#include "GeometryCacheLevelSequenceBakerCommands.h"
#include "GeometryCacheLevelSequenceBakerStyle.h"
#include "GeometryCacheLevelSequenceBakerSubsystem.h"
#include "LevelSequenceEditorModule.h"
#include "SequencerCustomizationManager.h"

DEFINE_LOG_CATEGORY(LogGeometryCacheLevelSequenceBaker);

#define LOCTEXT_NAMESPACE "FGeometryCacheLevelSequenceBakerModule"

void FGeometryCacheLevelSequenceBakerModule::StartupModule()
{
	FGeometryCacheLevelSequenceBakerStyle::Register();	
	FGeometryCacheLevelSequenceBakerCommands::Register();
	BakerSubsystemToolsetRegistration.Emplace(UGeometryCacheLevelSequenceBakerSubsystem::StaticClass());
	
	ILevelSequenceEditorModule& LevelSequenceEditorModule = FModuleManager::Get().LoadModuleChecked<ILevelSequenceEditorModule>("LevelSequenceEditor");
	CustomizationHandle = LevelSequenceEditorModule.RegisterAdditionalLevelSequenceEditorCustomization(FOnGetSequencerCustomizationInstance::CreateLambda([]()
	{
		return new FGeometryCacheLevelSequenceBakerCustomization();
	}));
}

void FGeometryCacheLevelSequenceBakerModule::ShutdownModule()
{
	FGeometryCacheLevelSequenceBaker::CancelBake(TEXT("the editor is shutting down"));

	ILevelSequenceEditorModule& LevelSequenceEditorModule = FModuleManager::Get().LoadModuleChecked<ILevelSequenceEditorModule>("LevelSequenceEditor");
	LevelSequenceEditorModule.UnregisterAdditionalLevelSequenceEditorCustomization(CustomizationHandle);

	BakerSubsystemToolsetRegistration.Reset();
}





#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FGeometryCacheLevelSequenceBakerModule, GeometryCacheLevelSequenceBaker)