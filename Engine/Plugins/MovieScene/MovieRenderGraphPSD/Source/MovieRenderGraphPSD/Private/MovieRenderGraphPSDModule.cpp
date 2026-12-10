// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"

#if WITH_EDITOR
#include "Editor/MovieGraphPSDNodeCustomization.h"
#include "MovieGraphPSDOutputNode.h"
#include "PropertyEditorModule.h"
#endif

class FMovieRenderGraphPSDModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
#if WITH_EDITOR
		FPropertyEditorModule& PropertyEditorModule =
			FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
		PropertyEditorModule.RegisterCustomClassLayout(
			UMovieGraphImageSequenceOutputNode_PSD::StaticClass()->GetFName(),
			FOnGetDetailCustomizationInstance::CreateStatic(&FMovieGraphPSDNodeCustomization::MakeInstance));
		PropertyEditorModule.NotifyCustomizationModuleChanged();
#endif
	}

	virtual void ShutdownModule() override
	{
#if WITH_EDITOR
		if (FModuleManager::Get().IsModuleLoaded(TEXT("PropertyEditor")))
		{
			FPropertyEditorModule& PropertyEditorModule =
				FModuleManager::GetModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
			PropertyEditorModule.UnregisterCustomClassLayout(
				UMovieGraphImageSequenceOutputNode_PSD::StaticClass()->GetFName());
			PropertyEditorModule.NotifyCustomizationModuleChanged();
		}
#endif
	}
};

IMPLEMENT_MODULE(FMovieRenderGraphPSDModule, MovieRenderGraphPSD)
