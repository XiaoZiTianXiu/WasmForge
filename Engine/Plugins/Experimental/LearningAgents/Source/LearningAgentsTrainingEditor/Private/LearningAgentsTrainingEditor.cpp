// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LearningAgentsTrainingEditor.h"
#include "LearningAgentsTrainerEditorDetails.h"
#include "LearningAgentsImitationTrainerEditor.h"
#include "LearningAgentsFlowMatchingTrainerEditor.h"
#include "PropertyEditorModule.h"
#include "PropertyEditorDelegates.h"
#include "Misc/CoreDelegates.h"

void FLearningAgentsTrainingEditorModule::StartupModule()
{
	FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	PropertyModule.RegisterCustomClassLayout(
		ALearningAgentsImitationTrainerEditor::StaticClass()->GetFName(),
		FOnGetDetailCustomizationInstance::CreateStatic(&FLearningAgentsTrainerEditorDetails::MakeInstance)
	);
	PropertyModule.RegisterCustomClassLayout(
		ALearningAgentsFlowMatchingTrainerEditor::StaticClass()->GetFName(),
		FOnGetDetailCustomizationInstance::CreateStatic(&FLearningAgentsTrainerEditorDetails::MakeInstance)
	);
}

void FLearningAgentsTrainingEditorModule::ShutdownModule()
{
	if (FModuleManager::Get().IsModuleLoaded("PropertyEditor"))
	{
		FPropertyEditorModule& PropertyModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
		PropertyModule.UnregisterCustomClassLayout(ALearningAgentsImitationTrainerEditor::StaticClass()->GetFName());
		PropertyModule.UnregisterCustomClassLayout(ALearningAgentsFlowMatchingTrainerEditor::StaticClass()->GetFName());
	}
}
	
IMPLEMENT_MODULE(FLearningAgentsTrainingEditorModule, LearningAgentsTrainingEditor)
