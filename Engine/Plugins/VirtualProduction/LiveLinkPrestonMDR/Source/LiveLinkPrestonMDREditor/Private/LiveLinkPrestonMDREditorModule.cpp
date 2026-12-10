// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveLinkPrestonMDREditorModule.h"

#include "LiveLinkPrestonMDRFactory.h"
#include "LiveLinkPrestonMDRSourcePanel.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "LiveLinkPrestonMDREditorModule"

void FLiveLinkPrestonMDREditorModule::StartupModule()
{
	// register the LiveLinkFactory panel
	auto BuildCreationPanel = [](const ULiveLinkPrestonMDRSourceFactory* Factory, ULiveLinkSourceFactory::FOnLiveLinkSourceCreated OnSourceCreated)
		-> TSharedPtr<SWidget>
	{
		return SNew(SLiveLinkPrestonMDRSourcePanel)
			.Factory(Factory)
			.OnSourceCreated(OnSourceCreated);
	};
	ULiveLinkPrestonMDRSourceFactory::OnBuildCreationPanel.BindLambda(BuildCreationPanel);
}

void FLiveLinkPrestonMDREditorModule::ShutdownModule()
{
	ULiveLinkPrestonMDRSourceFactory::OnBuildCreationPanel.Unbind();
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FLiveLinkPrestonMDREditorModule, LiveLinkPrestonMDREditor)
