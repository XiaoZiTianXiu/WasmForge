// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CamerasMarkingMenu.h"
#include "CoreTypes.h"
#include "Delegates/Delegate.h"
#include "EditorViewportCommands.h"
#include "IMarkingMenusModule.h"
#include "InputCoreTypes.h"
#include "Internationalization/Internationalization.h"
#include "LevelViewportMarkingMenuProvider.h"
#include "MarkingMenusLevelEditorCommands.h"
#include "MarkingMenusLevelEditorNames.h"
#include "MarkingMenuTypes.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "NavigationMarkingMenu.h"
#include "Templates/SharedPointer.h"
#include "ToolMenuOwner.h"
#include "ToolMenus.h"
#include "TransformMarkingMenus.h"

#define LOCTEXT_NAMESPACE "MarkingMenusLevelEditorModule"

/** Level Editor integration of the Marking Menus framework: the level viewport provider, its triggers and its menus. */
class FMarkingMenusLevelEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		FMarkingMenusLevelEditorCommands::Register();
		UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FMarkingMenusLevelEditorModule::RegisterMenus));
	}

	virtual void ShutdownModule() override
	{
		const FToolMenuOwner Owner(UE::MarkingMenus::LevelEditor::OwnerName.Resolve());

		UToolMenus::UnRegisterStartupCallback(this);
		UToolMenus::UnregisterOwner(Owner);
		if (IMarkingMenusModule::IsAvailable())
		{
			IMarkingMenusModule::Get().UnregisterOwner(Owner);
		}
		FMarkingMenusLevelEditorCommands::Unregister();
	}

private:
	void RegisterMenus()
	{
		using namespace UE::MarkingMenus::LevelEditor;

		const FToolMenuOwner Owner(OwnerName.Resolve());
		FToolMenuOwnerScoped OwnerScoped(Owner);

		RegisterNavigationMarkingMenu();
		RegisterCamerasMarkingMenu();
		RegisterTransformMarkingMenus();

		IMarkingMenusModule& MarkingMenusModule = IMarkingMenusModule::Get();
		MarkingMenusModule.RegisterContextProvider(ProviderName, MakeShared<FLevelViewportMarkingMenuProvider>(), 0, Owner);
		// Both triggers share the Navigation command, so rebinding its key moves them together. Cameras is key-only
		// and Animation adds the right mouse button, which replaces Cameras while the key is held.
		MarkingMenusModule.RegisterTrigger({ CamerasTriggerName, ProviderName, CamerasMenuName, FMarkingMenusLevelEditorCommands::Get().Navigation, EKeys::Invalid, EMarkingMenuTapBehavior::PassThrough, LOCTEXT("CamerasTriggerName", "Cameras") }, Owner);
		MarkingMenusModule.RegisterTrigger({ NavigationTriggerName, ProviderName, NavigationMenuName, FMarkingMenusLevelEditorCommands::Get().Navigation, EKeys::RightMouseButton, EMarkingMenuTapBehavior::PassThrough, LOCTEXT("NavigationTriggerName", "Animation") }, Owner);

		// Bound to the mode commands themselves, so rebinding a mode key in Keyboard Shortcuts moves its trigger.
		const FEditorViewportCommands& ViewportCommands = FEditorViewportCommands::Get();
		MarkingMenusModule.RegisterTrigger({ TranslateTriggerName, ProviderName, TranslateMenuName, ViewportCommands.TranslateMode, EKeys::LeftMouseButton, EMarkingMenuTapBehavior::PassThrough, LOCTEXT("TranslateTriggerName", "Translate") }, Owner);
		MarkingMenusModule.RegisterTrigger({ RotateTriggerName, ProviderName, RotateMenuName, ViewportCommands.RotateMode, EKeys::LeftMouseButton, EMarkingMenuTapBehavior::PassThrough, LOCTEXT("RotateTriggerName", "Rotate") }, Owner);
		MarkingMenusModule.RegisterTrigger({ ScaleTriggerName, ProviderName, ScaleMenuName, ViewportCommands.ScaleMode, EKeys::LeftMouseButton, EMarkingMenuTapBehavior::PassThrough, LOCTEXT("ScaleTriggerName", "Scale") }, Owner);

		const FName MenuNames[] = { NavigationMenuName.Resolve(), CamerasMenuName.Resolve(), TranslateMenuName.Resolve(), RotateMenuName.Resolve(), ScaleMenuName.Resolve() };
		for (const FName MenuName : MenuNames)
		{
			MarkingMenusModule.RegisterSuggestedCommandContext(MenuName, FName("EditorViewport"), Owner);
			MarkingMenusModule.RegisterSuggestedCommandContext(MenuName, FName("LevelViewport"), Owner);
		}
	}
};

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FMarkingMenusLevelEditorModule, MarkingMenusLevelEditor)
