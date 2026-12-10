// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigTabMarkingMenu.h"

#include "AnimMarkingMenusNames.h"
#include "ControlRigMarkingMenuUtils.h"
#include "EditMode/ControlRigEditMode.h"
#include "Framework/Commands/UICommandInfo.h"
#include "HAL/IConsoleManager.h"
#include "InputCoreTypes.h"
#include "Internationalization/Internationalization.h"
#include "LevelEditorMenuContext.h"
#include "LevelViewportMenuExtensions.h"
#include "MarkingMenusLevelEditorNames.h"
#include "SLevelViewport.h"
#include "Templates/SharedPointer.h"
#include "ToolMenu.h"
#include "ToolMenuContext.h"
#include "ToolMenuDelegates.h"
#include "ToolMenuEntry.h"
#include "ToolMenus.h"
#include "ToolMenuSection.h"
#include "UObject/NameTypes.h"

#define LOCTEXT_NAMESPACE "AnimMarkingMenusTabMenu"

namespace UE::AnimMarkingMenus::Private::TabMenu
{
	static TAutoConsoleVariable<bool> CVarUseTabMarkingMenu(
		UseTabMarkingMenuCVarName,
		true,
		TEXT("Switches Tab in Animation mode between the Control Rig marking menu (true) and Control Rig's classic Tab menu (false). ")
		TEXT("Takes effect on the next Tab press."),
		ECVF_Default);

	/** The command the Tab trigger uses, which opens Control Rig's classic Tab menu. */
	static const FName ClassicTabMenuCommandName("OpenSpacePickerWidget");

	static void ExecuteClassicTabMenu(const FToolMenuContext& InContext)
	{
		ExecuteControlRigModeCommand(InContext, ClassicTabMenuCommandName);
	}

	/** Adds Tab..., which does what a Tab tap does and is greyed when that would open nothing. */
	static void AddClassicTabMenuEntry(FToolMenuSection& InSection, const TSharedRef<SLevelViewport>& InViewport)
	{
		FControlRigEditMode* Mode = FindActiveControlRigEditMode(*InViewport);
		const TSharedPtr<FUICommandInfo> Command = FindControlRigCommand(ClassicTabMenuCommandName);
		if (Mode == nullptr || !Command.IsValid())
		{
			return;
		}

		// Checked once as the menu is built: the marking menu re-reads enabled states every frame, CanOpenTabMenu runs every
		// Tab menu extension, and the selection cannot change while the menu is held.
		const bool bCanOpenTabMenu = Mode->CanOpenTabMenu();

		FToolUIAction Action;
		Action.ExecuteAction = FToolMenuExecuteAction::CreateStatic(&ExecuteClassicTabMenu);
		Action.CanExecuteAction = FToolMenuCanExecuteAction::CreateLambda([bCanOpenTabMenu](const FToolMenuContext&)
		{
			return bCanOpenTabMenu;
		});

		InSection.AddEntry(FToolMenuEntry::InitMenuEntry(
			"ClassicTabMenu",
			LOCTEXT("ClassicTabMenuLabel", "Tab..."),
			LOCTEXT("ClassicTabMenuTooltip", "Open the classic Tab menu: space picker, pose, Blueprint utility actions and plugin entries"),
			Command->GetIcon(),
			FToolUIActionChoice(Action)));
	}

	static void BuildControlRigSections(UToolMenu* InMenu)
	{
		if (!CVarUseTabMarkingMenu.GetValueOnGameThread())
		{
			return;
		}

		const TSharedPtr<SLevelViewport> Viewport = ULevelViewportContext::GetLevelViewport(InMenu);
		if (!Viewport.IsValid() || FindActiveControlRigEditMode(*Viewport) == nullptr)
		{
			return;
		}
		const TSharedRef<SLevelViewport> ViewportRef = Viewport.ToSharedRef();

		// The dynamic section is replaced by the sections built here, so these names are the ones the layout sees.
		AddControlRigCommandEntry(InMenu->AddSection(::LexToString(EMarkingMenuSlot::NW)), "SaveWholePose", ViewportRef);
		AddControlRigCommandEntry(InMenu->AddSection(::LexToString(EMarkingMenuSlot::N)), "SelectAllControls", ViewportRef);
		AddControlRigCommandEntry(InMenu->AddSection(::LexToString(EMarkingMenuSlot::NE)), "PastePose", ViewportRef);
		AddControlRigCommandEntry(InMenu->AddSection(::LexToString(EMarkingMenuSlot::W)), "SelectMirroredControls", ViewportRef);
		AddControlRigPivotToolEntry(InMenu->AddSection(::LexToString(EMarkingMenuSlot::E)), ViewportRef);
		AddControlRigCommandEntry(
			InMenu->AddSection(::LexToString(EMarkingMenuSlot::SW)),
			"AddMirroredControlsToSelection",
			ViewportRef,
			LOCTEXT("AddMirroredControlsLabel", "Add Mirrored Controls"));
		// Control Rig's own label for this command has a typo.
		AddControlRigCommandEntry(InMenu->AddSection(::LexToString(EMarkingMenuSlot::S)), "ZeroTransforms", ViewportRef, LOCTEXT("ZeroTransformsLabel", "Zero Transforms"));
		AddControlRigCommandEntry(
			InMenu->AddSection(::LexToString(EMarkingMenuSlot::SE)),
			"SetAnimLayerPassthroughKey",
			ViewportRef,
			LOCTEXT("AnimLayerPassthroughLabel", "Set Anim Layer Passthrough"));

		FToolMenuSection& OverflowSection = InMenu->AddSection(::LexToString(EMarkingMenuSlot::Overflow));
		AddClassicTabMenuEntry(OverflowSection, ViewportRef);
		AddControlRigCommandEntry(OverflowSection, "MirrorSelectedControls", ViewportRef);
		AddControlRigCommandEntry(OverflowSection, "ToggleAllManipulators", ViewportRef);
		AddControlRigCommandEntry(OverflowSection, "ToggleMotionTrails", ViewportRef);
	}
}

namespace UE::AnimMarkingMenus::Private
{
	void RegisterControlRigTabMarkingMenu()
	{
		// UnregisterOwner strips this module's sections but leaves the menu registered, so a restarted module refills it.
		UToolMenu* Menu = UToolMenus::Get()->RegisterMenu(ControlRigMenuName.Resolve(), NAME_None, EMultiBoxType::Menu, false);
		if (Menu == nullptr)
		{
			return;
		}

		Menu->AddDynamicSection("ControlRig", FNewSectionConstructChoice(FNewToolMenuDelegate::CreateStatic(&TabMenu::BuildControlRigSections)));
	}

	FMarkingMenuTrigger MakeControlRigTabTrigger()
	{
		FMarkingMenuTrigger Trigger;
		Trigger.Name = ControlRigTriggerName.Resolve();
		Trigger.ProviderName = UE::MarkingMenus::LevelEditor::ProviderName.Resolve();
		Trigger.MenuName = ControlRigMenuName.Resolve();
		Trigger.Command = FindControlRigCommand(TabMenu::ClassicTabMenuCommandName);
		Trigger.MouseButton = EKeys::Invalid;
		Trigger.TapBehavior = EMarkingMenuTapBehavior::PassThrough;
		Trigger.DisplayName = LOCTEXT("ControlRigTriggerName", "Control Rig");
		return Trigger;
	}
}

#undef LOCTEXT_NAMESPACE
