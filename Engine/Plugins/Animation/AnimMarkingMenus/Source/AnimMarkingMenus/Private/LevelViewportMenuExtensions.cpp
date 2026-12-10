// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelViewportMenuExtensions.h"

#include "ControlRigMarkingMenuUtils.h"
#include "EditMode/ControlRigEditMode.h"
#include "EditorModeManager.h"
#include "EditorViewportClient.h"
#include "EditorViewportCommands.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Framework/Commands/UICommandList.h"
#include "InteractiveToolManager.h"
#include "Internationalization/Internationalization.h"
#include "LevelEditorMenuContext.h"
#include "LevelEditorViewport.h"
#include "MarkingMenusLevelEditorNames.h"
#include "MarkingMenusSequencerBlendSliders.h"
#include "MarkingMenuTypes.h"
#include "Misc/Attribute.h"
#include "SLevelViewport.h"
#include "Styling/SlateTypes.h"
#include "Templates/SharedPointer.h"
#include "Textures/SlateIcon.h"
#include "Toolkits/BaseToolkit.h"
#include "Tools/EdModeInteractiveToolsContext.h"
#include "ToolMenu.h"
#include "ToolMenuContext.h"
#include "ToolMenuDelegates.h"
#include "ToolMenuEntry.h"
#include "ToolMenus.h"
#include "ToolMenuSection.h"

#define LOCTEXT_NAMESPACE "AnimMarkingMenusLevelViewport"

namespace UE::AnimMarkingMenus::Private::LevelViewportExtensions
{
	/** Adds a dynamic entry to the slot's section of a registered menu. */
	static void AddDynamicEntryToSlot(FName InMenuName, EMarkingMenuSlot InSlot, FName InBlockName, const FNewToolMenuSectionDelegate& InConstruct)
	{
		UToolMenu* Menu = UToolMenus::Get()->ExtendMenu(InMenuName);
		if (Menu == nullptr)
		{
			return;
		}
		Menu->FindOrAddSection(::LexToString(InSlot)).AddDynamicEntry(InBlockName, InConstruct);
	}

	/**
	 * As AddControlRigCommandEntry, but runs the command through the Control Rig toolkit's command list.
	 * FConstrainToolsManager maps its commands there, not on the mode's list. Adds nothing without a toolkit or a command.
	 * The entry is named by the command, with the command's own label unless an override is given.
	 */
	static void AddControlRigToolkitCommandEntry(
		FToolMenuSection& InSection,
		const TSharedPtr<FUICommandInfo>& InCommand,
		const TSharedRef<SLevelViewport>& InViewport,
		const TAttribute<FText>& InLabelOverride = TAttribute<FText>())
	{
		FControlRigEditMode* Mode = FindActiveControlRigEditMode(*InViewport);
		if (Mode == nullptr || !InCommand.IsValid())
		{
			return;
		}

		const TSharedPtr<FModeToolkit> Toolkit = Mode->GetToolkit();
		if (!Toolkit.IsValid())
		{
			return;
		}

		const TSharedPtr<FUICommandList> ToolkitCommands = Toolkit->GetToolkitCommands();
		InSection.AddEntry(FToolMenuEntry::InitMenuEntryWithCommandList(InCommand, ToolkitCommands, InLabelOverride));
	}

	/** SequencerAnimTools registers the pivot tool under this name (SequencerToolsEditMode.cpp), and Control Rig's TogglePivotMode toggles it. */
	static const TCHAR* const PivotToolName = TEXT("SequencerPivotTool");

	/** The viewport's tool manager, or null when the viewport or its mode tools have no tools context. */
	static UInteractiveToolManager* FindToolManager(const FToolMenuContext& InContext)
	{
		const TSharedPtr<SLevelViewport> Viewport = ULevelViewportContext::GetLevelViewport(InContext);
		if (!Viewport.IsValid())
		{
			return nullptr;
		}

		FEditorModeTools* ModeTools = Viewport->GetLevelViewportClient().GetModeTools();
		if (ModeTools == nullptr)
		{
			return nullptr;
		}

		UModeManagerInteractiveToolsContext* ToolsContext = ModeTools->GetInteractiveToolsContext();
		return ToolsContext != nullptr ? ToolsContext->ToolManager.Get() : nullptr;
	}

	static void ExecutePivotTool(const FToolMenuContext& InContext)
	{
		ExecuteControlRigModeCommand(InContext, "TogglePivotMode");
	}

	/** True while the pivot tool is on, so it can always be turned off, and otherwise only when its builder accepts the selection. */
	static bool CanExecutePivotTool(const FToolMenuContext& InContext)
	{
		UInteractiveToolManager* ToolManager = FindToolManager(InContext);
		if (ToolManager == nullptr)
		{
			return false;
		}

		return ToolManager->GetActiveToolName(EToolSide::Left) == PivotToolName
			|| ToolManager->CanActivateTool(EToolSide::Left, PivotToolName);
	}

	static ECheckBoxState GetPivotToolCheckState(const FToolMenuContext& InContext)
	{
		UInteractiveToolManager* ToolManager = FindToolManager(InContext);
		if (ToolManager != nullptr && ToolManager->GetActiveToolName(EToolSide::Left) == PivotToolName)
		{
			return ECheckBoxState::Checked;
		}
		return ECheckBoxState::Unchecked;
	}

	/** Adds a dynamic Navigation entry for a Control Rig command that is present only while Animation mode is active. */
	static void AddNavigationControlRigEntry(EMarkingMenuSlot InSlot, FName InBlockName, FName InCommandName, bool bInUseToolkitCommands)
	{
		AddDynamicEntryToSlot(
			UE::MarkingMenus::LevelEditor::NavigationMenuName.Resolve(),
			InSlot,
			InBlockName,
			FNewToolMenuSectionDelegate::CreateLambda([InCommandName, bInUseToolkitCommands](FToolMenuSection& InSection)
			{
				const TSharedPtr<SLevelViewport> Viewport = ULevelViewportContext::GetLevelViewport(InSection);
				if (!Viewport.IsValid())
				{
					return;
				}

				if (bInUseToolkitCommands)
				{
					AddControlRigToolkitCommandEntry(InSection, FindControlRigCommand(InCommandName), Viewport.ToSharedRef());
				}
				else
				{
					AddControlRigCommandEntry(InSection, InCommandName, Viewport.ToSharedRef());
				}
			}));
	}

	/** Adds the Blend Sliders submenu entry while Animation mode is active. The tween commands are mapped on the mode's command bindings, which the context holds through the toolkit list. */
	static void AddControlRigBlendSlidersEntry(FToolMenuSection& InSection)
	{
		const TSharedPtr<SLevelViewport> Viewport = ULevelViewportContext::GetLevelViewport(InSection);
		if (!Viewport.IsValid() || FindActiveControlRigEditMode(*Viewport) == nullptr)
		{
			return;
		}

		UE::MarkingMenus::SequencerMenus::AddBlendSlidersSubMenuEntry(InSection);
	}

	/** These run through the toolkit list because Control Rig appends its constraints binder list there (ConstrainToolsManager.cpp:130), not to the mode's list. */
	static void AddControlRigConstraintEntries(FToolMenuSection& InSection)
	{
		const TSharedPtr<SLevelViewport> Viewport = ULevelViewportContext::GetLevelViewport(InSection);
		if (!Viewport.IsValid())
		{
			return;
		}

		// "Bake" and "Cycle" are too terse in the Overflow list, so the overrides say what they act on.
		AddControlRigToolkitCommandEntry(InSection, FindControlRigConstraintsCommand("CreateConstraint"), Viewport.ToSharedRef());
		AddControlRigToolkitCommandEntry(InSection, FindControlRigConstraintsCommand("Bake"), Viewport.ToSharedRef(), LOCTEXT("BakeConstraintLabel", "Bake Constraint"));
		AddControlRigToolkitCommandEntry(InSection, FindControlRigConstraintsCommand("ToggleCycle"), Viewport.ToSharedRef(), LOCTEXT("ToggleCycleLabel", "Toggle Cycle"));
	}

	static void ExecuteFrameSelected(const FToolMenuContext& InContext)
	{
		const TSharedPtr<SLevelViewport> Viewport = ULevelViewportContext::GetLevelViewport(InContext);
		if (!Viewport.IsValid())
		{
			return;
		}

		// FrameSelection does nothing without selected controls, and then the viewport frames the selected actors.
		if (ExecuteControlRigModeCommand(InContext, "FrameSelection"))
		{
			return;
		}

		const TSharedPtr<FUICommandInfo>& FocusCommand = FEditorViewportCommands::Get().FocusViewportToSelection;
		const TSharedPtr<FUICommandList>& ViewportCommands = Viewport->GetCommandList();
		if (FocusCommand.IsValid() && ViewportCommands.IsValid())
		{
			ViewportCommands->TryExecuteAction(FocusCommand.ToSharedRef());
		}
	}

	static bool CanExecuteFrameSelected(const FToolMenuContext& InContext)
	{
		return ULevelViewportContext::GetLevelViewport(InContext).IsValid();
	}

	static void ReplaceFrameSelected(FName InMenuName, EMarkingMenuSlot InSlot)
	{
		const TSharedPtr<FUICommandInfo>& FocusCommand = FEditorViewportCommands::Get().FocusViewportToSelection;
		UToolMenu* Menu = UToolMenus::Get()->ExtendMenu(InMenuName);
		if (Menu == nullptr || !FocusCommand.IsValid())
		{
			return;
		}

		FToolUIAction Action;
		Action.ExecuteAction = FToolMenuExecuteAction::CreateStatic(&ExecuteFrameSelected);
		Action.CanExecuteAction = FToolMenuCanExecuteAction::CreateStatic(&CanExecuteFrameSelected);

		// Same entry name as the command entry the menu registers, so this replaces it in place.
		Menu->FindOrAddSection(::LexToString(InSlot)).AddEntry(
			FToolMenuEntry::InitMenuEntry(
				FocusCommand->GetCommandName(),
				FocusCommand->GetLabel(),
				FocusCommand->GetDescription(),
				FocusCommand->GetIcon(),
				FToolUIActionChoice(Action)));
	}
}

namespace UE::AnimMarkingMenus::Private
{
	void AddControlRigCommandEntry(
		FToolMenuSection& InSection,
		FName InCommandName,
		const TSharedRef<SLevelViewport>& InViewport,
		const TAttribute<FText>& InLabelOverride)
	{
		const FControlRigEditMode* Mode = FindActiveControlRigEditMode(*InViewport);
		const TSharedPtr<FUICommandInfo> Command = FindControlRigCommand(InCommandName);
		if (Mode == nullptr || !Command.IsValid())
		{
			return;
		}

		InSection.AddEntry(FToolMenuEntry::InitMenuEntryWithCommandList(Command, Mode->GetCommandBindings(), InLabelOverride));
	}

	void AddControlRigPivotToolEntry(FToolMenuSection& InSection, const TSharedRef<SLevelViewport>& InViewport)
	{
		using namespace UE::AnimMarkingMenus::Private::LevelViewportExtensions;

		const FControlRigEditMode* Mode = FindActiveControlRigEditMode(*InViewport);
		const TSharedPtr<FUICommandInfo> Command = FindControlRigCommand("TogglePivotMode");
		if (Mode == nullptr || !Command.IsValid())
		{
			return;
		}

		FToolUIAction Action;
		Action.ExecuteAction = FToolMenuExecuteAction::CreateStatic(&ExecutePivotTool);
		Action.CanExecuteAction = FToolMenuCanExecuteAction::CreateStatic(&CanExecutePivotTool);
		Action.GetActionCheckState = FToolMenuGetActionCheckState::CreateStatic(&GetPivotToolCheckState);

		InSection.AddEntry(FToolMenuEntry::InitMenuEntry(
			Command->GetCommandName(),
			Command->GetLabel(),
			Command->GetDescription(),
			Command->GetIcon(),
			FToolUIActionChoice(Action),
			EUserInterfaceActionType::ToggleButton));
	}

	void ExtendLevelViewportMarkingMenus()
	{
		using namespace UE::AnimMarkingMenus::Private::LevelViewportExtensions;
		using namespace UE::MarkingMenus::LevelEditor;

		ReplaceFrameSelected(NavigationMenuName.Resolve(), EMarkingMenuSlot::SE);

		AddNavigationControlRigEntry(EMarkingMenuSlot::N, "ControlRig.OpenConstraintsTab", "OpenConstraintsTab", true);
		AddNavigationControlRigEntry(EMarkingMenuSlot::NW, "ControlRig.OpenSpacesTab", "OpenSpacesTab", true);
		AddNavigationControlRigEntry(EMarkingMenuSlot::NE, "ControlRig.OpenSnapperTab", "OpenSnapperTab", true);
		AddDynamicEntryToSlot(
			NavigationMenuName.Resolve(),
			EMarkingMenuSlot::W,
			"ControlRig.TogglePivotMode",
			FNewToolMenuSectionDelegate::CreateLambda([](FToolMenuSection& InSection)
			{
				const TSharedPtr<SLevelViewport> Viewport = ULevelViewportContext::GetLevelViewport(InSection);
				if (Viewport.IsValid())
				{
					AddControlRigPivotToolEntry(InSection, Viewport.ToSharedRef());
				}
			}));
		AddNavigationControlRigEntry(EMarkingMenuSlot::E, "ControlRig.ToggleMotionTrails", "ToggleMotionTrails", false);

		AddDynamicEntryToSlot(
			NavigationMenuName.Resolve(),
			EMarkingMenuSlot::SW,
			"ControlRig.BlendSliders",
			FNewToolMenuSectionDelegate::CreateStatic(&AddControlRigBlendSlidersEntry));
		AddDynamicEntryToSlot(
			NavigationMenuName.Resolve(),
			EMarkingMenuSlot::Overflow,
			"ControlRig.Constraints",
			FNewToolMenuSectionDelegate::CreateStatic(&AddControlRigConstraintEntries));
	}
}

#undef LOCTEXT_NAMESPACE
