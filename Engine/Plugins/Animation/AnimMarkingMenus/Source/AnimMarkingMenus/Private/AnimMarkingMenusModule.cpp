// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMarkingMenusNames.h"
#include "ControlRigTabMarkingMenu.h"
#include "CoreTypes.h"
#include "Delegates/Delegate.h"
#include "IMarkingMenusModule.h"
#include "InputCoreTypes.h"
#include "Internationalization/Internationalization.h"
#include "LevelViewportMenuExtensions.h"
#include "MarkingMenusLevelEditorNames.h"
#include "MarkingMenusSequencerNames.h"
#include "MarkingMenuTypes.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "ToolMenuOwner.h"
#include "ToolMenus.h"

#define LOCTEXT_NAMESPACE "AnimMarkingMenusModule"

/** Control Rig integration of the Marking Menus framework: the Control Rig entries of the level viewport menus and the Animation mode menu. */
class FAnimMarkingMenusModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		// Loading ControlRigEditor registers the Control Rig commands, and loading MarkingMenusLevelEditor
		// makes its menus register before ours so that we can extend them.
		FModuleManager::LoadModuleChecked<IModuleInterface>("MarkingMenusLevelEditor");
		FModuleManager::LoadModuleChecked<IModuleInterface>("ControlRigEditor");

		UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FAnimMarkingMenusModule::RegisterMenus));
	}

	virtual void ShutdownModule() override
	{
		const FToolMenuOwner Owner(UE::AnimMarkingMenus::OwnerName.Resolve());

		UToolMenus::UnRegisterStartupCallback(this);
		UToolMenus::UnregisterOwner(Owner);
		if (IMarkingMenusModule::IsAvailable())
		{
			IMarkingMenusModule::Get().UnregisterOwner(Owner);
		}
	}

private:
	void RegisterMenus()
	{
		const FToolMenuOwner Owner(UE::AnimMarkingMenus::OwnerName.Resolve());
		FToolMenuOwnerScoped OwnerScoped(Owner);

		UE::AnimMarkingMenus::Private::ExtendLevelViewportMarkingMenus();
		UE::AnimMarkingMenus::Private::RegisterControlRigTabMarkingMenu();
		IMarkingMenusModule::Get().RegisterTrigger(UE::AnimMarkingMenus::Private::MakeControlRigTabTrigger(), Owner);

		// The Blend Sliders menu itself is registered by MarkingMenusSequencer. Animation's SW entry opens it, and this trigger
		// opens it directly. No key of its own: the user assigns one, so a null command means no key chord to share.
		IMarkingMenusModule::Get().RegisterSubMenuTarget(
			UE::MarkingMenus::LevelEditor::NavigationMenuName.Resolve(),
			UE::MarkingMenus::SequencerMenus::BlendSlidersEntryName.Resolve(),
			UE::MarkingMenus::SequencerMenus::BlendSlidersMenuName.Resolve(),
			Owner);
		IMarkingMenusModule::Get().RegisterTrigger(
			{
				UE::AnimMarkingMenus::LevelViewportBlendSlidersTriggerName.Resolve(),
				UE::MarkingMenus::LevelEditor::ProviderName.Resolve(),
				UE::MarkingMenus::SequencerMenus::BlendSlidersMenuName.Resolve(),
				nullptr,
				EKeys::Invalid,
				EMarkingMenuTapBehavior::PassThrough,
				LOCTEXT("LevelViewportBlendSlidersTriggerName", "Blend Sliders")
			},
			Owner);

		// Looked up by name because the Control Rig edit mode commands are private to Control Rig. Cameras is left out: it has no rig commands.
		const FName MenuNames[] =
		{
			UE::AnimMarkingMenus::ControlRigMenuName.Resolve(),
			UE::MarkingMenus::LevelEditor::NavigationMenuName.Resolve(),
			UE::MarkingMenus::LevelEditor::TranslateMenuName.Resolve(),
			UE::MarkingMenus::LevelEditor::RotateMenuName.Resolve(),
			UE::MarkingMenus::LevelEditor::ScaleMenuName.Resolve()
		};
		for (const FName MenuName : MenuNames)
		{
			IMarkingMenusModule::Get().RegisterSuggestedCommandContext(MenuName, FName("ControlRigEditMode"), Owner);
		}
	}
};

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FAnimMarkingMenusModule, AnimMarkingMenus)
