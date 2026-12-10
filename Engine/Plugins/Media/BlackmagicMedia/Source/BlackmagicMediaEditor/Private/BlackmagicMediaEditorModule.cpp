// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Brushes/SlateImageBrush.h"
#include "Interfaces/IPluginManager.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleMacros.h"
#include "Styling/SlateStyleRegistry.h"
#include "Templates/UniquePtr.h"

#define LOCTEXT_NAMESPACE "BlackmagicMediaEditor"

/**
 * Implements the MediaEditor module.
 */
class FBlackmagicMediaEditorModule : public IModuleInterface
{
public:

	//~ IModuleInterface interface

	virtual void StartupModule() override
	{
		RegisterStyle();
	}

	virtual void ShutdownModule() override
	{
		if (!UObjectInitialized() && !IsEngineExitRequested())
		{
			UnregisterStyle();	
		}
	}

private:
	TUniquePtr<FSlateStyleSet> StyleInstance;

private:

	void RegisterStyle()
	{
#define RootToContentDir StyleInstance->RootToContentDir

		StyleInstance = MakeUnique<FSlateStyleSet>("BlackmagicStyle");

		TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("BlackmagicMedia"));
		if (Plugin.IsValid())
		{
			StyleInstance->SetContentRoot(FPaths::Combine(Plugin->GetContentDir(), TEXT("Editor/Icons")));
		}

		StyleInstance->Set("ClassThumbnail.BlackmagicMediaSource", new IMAGE_BRUSH("BlackmagicMediaSource_64x", CoreStyleConstants::Icon64x64));
		StyleInstance->Set("ClassIcon.BlackmagicMediaSource", new IMAGE_BRUSH("BlackmagicMediaSource_20x", CoreStyleConstants::Icon20x20));
		StyleInstance->Set("ClassThumbnail.BlackmagicMediaOutput", new IMAGE_BRUSH("BlackmagicMediaOutput_64x", CoreStyleConstants::Icon64x64));
		StyleInstance->Set("ClassIcon.BlackmagicMediaOutput", new IMAGE_BRUSH("BlackmagicMediaOutput_20x", CoreStyleConstants::Icon20x20));

		FSlateStyleRegistry::RegisterSlateStyle(*StyleInstance.Get());

#undef RootToContentDir
	}

	void UnregisterStyle()
	{
		FSlateStyleRegistry::UnRegisterSlateStyle(*StyleInstance.Get());
		StyleInstance.Reset();
	}
};



IMPLEMENT_MODULE(FBlackmagicMediaEditorModule, BlackmagicMediaEditor);

#undef LOCTEXT_NAMESPACE

