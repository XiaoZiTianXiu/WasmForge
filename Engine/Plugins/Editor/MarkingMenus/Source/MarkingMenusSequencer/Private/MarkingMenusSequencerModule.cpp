// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreTypes.h"
#include "CurveEditorCommands.h"
#include "Delegates/Delegate.h"
#include "IMarkingMenusModule.h"
#include "ISequencer.h"
#include "ISequencerModule.h"
#include "InputCoreTypes.h"
#include "Internationalization/Internationalization.h"
#include "Logging/LogMacros.h"
#include "MarkingMenusLevelEditorContext.h"
#include "MarkingMenusSequencerNames.h"
#include "MarkingMenuTypes.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "SequencerCommands.h"
#include "SequencerCurveEditorMarkingMenuProvider.h"
#include "SequencerMarkingMenuProvider.h"
#include "SequencerMarkingMenus.h"
#include "Templates/SharedPointer.h"
#include "ToolMenuOwner.h"
#include "ToolMenus.h"
#include "TweeningUtilsCommands.h"

#define LOCTEXT_NAMESPACE "MarkingMenusSequencerModule"

// LogMarkingMenus is declared in a private header of the MarkingMenus module and not exported.
DEFINE_LOG_CATEGORY_STATIC(LogMarkingMenusSequencer, Log, All);

/** Sequencer integration of the Marking Menus framework: the Sequencer and Curve Editor providers, their triggers and their menus. */
class FMarkingMenusSequencerModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		Provider = MakeShared<FSequencerMarkingMenuProvider>();
		CurveEditorProvider = MakeShared<FSequencerCurveEditorMarkingMenuProvider>(Provider.ToSharedRef());

		// Its startup registers FCurveEditorCommands, which the Curve Editor menus need when the ToolMenus callback runs.
		FModuleManager::Get().LoadModuleChecked(TEXT("CurveEditor"));

		ISequencerModule& SequencerModule = FModuleManager::LoadModuleChecked<ISequencerModule>("Sequencer");
		SequencerCreatedHandle = SequencerModule.RegisterOnSequencerCreated(FOnSequencerCreated::FDelegate::CreateRaw(this, &FMarkingMenusSequencerModule::OnSequencerCreated));

		// The viewport's Sequencer shortcut keys bypass every command list a level viewport menu sees.
		LevelViewportMenuContextHandle = UE::MarkingMenus::LevelEditor::OnPopulateLevelViewportMenuContext().AddSP(Provider.ToSharedRef(), &FSequencerMarkingMenuProvider::AppendLevelEditorSequencerCommands);

		// The Cameras menu asks this hook for its SW entry each time it opens, and falls back to Bookmarks.
		UE::MarkingMenus::LevelEditor::OnAddCamerasSequenceEntry().BindSP(Provider.ToSharedRef(), &FSequencerMarkingMenuProvider::AddCameraCutsEntry);

		UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FMarkingMenusSequencerModule::RegisterMenus));
	}

	virtual void ShutdownModule() override
	{
		const FToolMenuOwner Owner(UE::MarkingMenus::SequencerMenus::OwnerName.Resolve());

		UToolMenus::UnRegisterStartupCallback(this);
		UToolMenus::UnregisterOwner(Owner);
		if (IMarkingMenusModule::IsAvailable())
		{
			IMarkingMenusModule::Get().UnregisterOwner(Owner);
		}

		if (ISequencerModule* SequencerModule = FModuleManager::GetModulePtr<ISequencerModule>("Sequencer"))
		{
			SequencerModule->UnregisterOnSequencerCreated(SequencerCreatedHandle);
		}
		SequencerCreatedHandle.Reset();

		UE::MarkingMenus::LevelEditor::OnPopulateLevelViewportMenuContext().Remove(LevelViewportMenuContextHandle);
		LevelViewportMenuContextHandle.Reset();
		// The hook is single-cast, so only clear it while it is still ours.
		if (UE::MarkingMenus::LevelEditor::OnAddCamerasSequenceEntry().IsBoundToObject(Provider.Get()))
		{
			UE::MarkingMenus::LevelEditor::OnAddCamerasSequenceEntry().Unbind();
		}
		CurveEditorProvider.Reset();
		Provider.Reset();
	}

private:
	void OnSequencerCreated(TSharedRef<ISequencer> InSequencer)
	{
		if (Provider.IsValid())
		{
			Provider->TrackSequencer(InSequencer);
		}
	}

	void RegisterMenus()
	{
		using namespace UE::MarkingMenus::SequencerMenus;

		if (!Provider.IsValid())
		{
			return;
		}

		const FToolMenuOwner Owner(OwnerName.Resolve());
		FToolMenuOwnerScoped OwnerScoped(Owner);

		IMarkingMenusModule& MarkingMenusModule = IMarkingMenusModule::Get();

		// The Blend Sliders menu needs only the tween commands, so it doesn't wait for the Sequencer's.
		const bool bHasBlendSliders = UE::TweeningUtilsEditor::FTweeningUtilsCommands::IsRegistered();
		if (bHasBlendSliders)
		{
			RegisterBlendSlidersMarkingMenu();
			MarkingMenusModule.RegisterSuggestedCommandContext(BlendSlidersMenuName, TweeningCommandContextName, Owner);
		}

		// Commands are not registered when the editor runs without rendering.
		if (!FSequencerCommands::IsRegistered())
		{
			UE_LOGF(LogMarkingMenusSequencer, Log, "Sequencer marking menus are unavailable because Sequencer commands are not registered, for example when running without rendering.");
			return;
		}

		RegisterSequencerMarkingMenus();

		MarkingMenusModule.RegisterContextProvider(ProviderName, Provider.ToSharedRef(), 0, Owner);

		// Both share Play's command, so a tap still plays and rebinding Play moves the triggers.
		const FSequencerCommands& SequencerCommands = FSequencerCommands::Get();
		MarkingMenusModule.RegisterTrigger({ MainTriggerName, ProviderName, MainMenuName, SequencerCommands.TogglePlay, EKeys::Invalid, EMarkingMenuTapBehavior::PassThrough, LOCTEXT("MainTriggerName", "Sequencer") }, Owner);
		MarkingMenusModule.RegisterTrigger({ InterpolationTriggerName, ProviderName, InterpolationMenuName, SequencerCommands.TogglePlay, EKeys::RightMouseButton, EMarkingMenuTapBehavior::PassThrough, LOCTEXT("InterpolationTriggerName", "Key Interpolation") }, Owner);

		MarkingMenusModule.RegisterSuggestedCommandContext(MainMenuName, CommandContextName, Owner);
		MarkingMenusModule.RegisterSuggestedCommandContext(InterpolationMenuName, CommandContextName, Owner);

		if (!CurveEditorProvider.IsValid() || !FCurveEditorCommands::IsRegistered())
		{
			UE_LOGF(LogMarkingMenusSequencer, Log, "Curve Editor marking menus are unavailable because Curve Editor commands are not registered, for example when running without rendering.");
			return;
		}

		RegisterSequencerCurveEditorMarkingMenus();
		MarkingMenusModule.RegisterSubMenuTarget(CurveEditorMainMenuName, CurveEditorTangentsEntryName, InterpolationMenuName, Owner);
		MarkingMenusModule.RegisterContextProvider(CurveEditorProviderName, CurveEditorProvider.ToSharedRef(), 0, Owner);

		// Same chords as the Sequencer triggers; the Curve Editor provider matches only over its panel.
		MarkingMenusModule.RegisterTrigger({ CurveEditorMainTriggerName, CurveEditorProviderName, CurveEditorMainMenuName, SequencerCommands.TogglePlay, EKeys::Invalid, EMarkingMenuTapBehavior::PassThrough, LOCTEXT("CurveEditorMainTriggerName", "Curve Editor") }, Owner);
		MarkingMenusModule.RegisterTrigger({ CurveEditorTangentsTriggerName, CurveEditorProviderName, InterpolationMenuName, SequencerCommands.TogglePlay, EKeys::RightMouseButton, EMarkingMenuTapBehavior::PassThrough, LOCTEXT("CurveEditorTangentsTriggerName", "Curve Editor Tangents") }, Owner);

		// Without the tween commands the main menu has no Blend Sliders entry, so there is nothing to target or trigger.
		if (bHasBlendSliders)
		{
			MarkingMenusModule.RegisterSubMenuTarget(CurveEditorMainMenuName, BlendSlidersEntryName, BlendSlidersMenuName, Owner);

			// No key of its own: the user assigns one. A null command means no key chord to share.
			MarkingMenusModule.RegisterTrigger({ CurveEditorBlendSlidersTriggerName, CurveEditorProviderName, BlendSlidersMenuName, nullptr, EKeys::Invalid, EMarkingMenuTapBehavior::PassThrough, LOCTEXT("CurveEditorBlendSlidersTriggerName", "Curve Editor Blend Sliders") }, Owner);
		}

		MarkingMenusModule.RegisterSuggestedCommandContext(CurveEditorMainMenuName, CurveEditorCommandContextName, Owner);
		MarkingMenusModule.RegisterSuggestedCommandContext(CurveEditorMainMenuName, CommandContextName, Owner);
		// The shared interpolation menu already suggests the Sequencer context; over the Curve Editor it runs Curve Editor commands.
		MarkingMenusModule.RegisterSuggestedCommandContext(InterpolationMenuName, CurveEditorCommandContextName, Owner);
	}

	TSharedPtr<FSequencerMarkingMenuProvider> Provider;
	TSharedPtr<FSequencerCurveEditorMarkingMenuProvider> CurveEditorProvider;
	FDelegateHandle SequencerCreatedHandle;
	FDelegateHandle LevelViewportMenuContextHandle;
};

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FMarkingMenusSequencerModule, MarkingMenusSequencer)
