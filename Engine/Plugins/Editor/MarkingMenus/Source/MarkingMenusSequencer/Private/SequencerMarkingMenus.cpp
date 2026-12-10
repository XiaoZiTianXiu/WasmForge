// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequencerMarkingMenus.h"

#include "Containers/ArrayView.h"
#include "CurveEditorCommands.h"
#include "Delegates/Delegate.h"
#include "Filters/CurveEditorEulerFilter.h"
#include "Filters/CurveEditorFilterBase.h"
#include "Filters/PromotedFilterContainer.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/Commands/UICommandInfo.h"
#include "ICurveEditorModule.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/Text.h"
#include "MarkingMenusSequencerBlendSliders.h"
#include "MarkingMenusSequencerNames.h"
#include "MarkingMenuTypes.h"
#include "Misc/Attribute.h"
#include "SequencerCommands.h"
#include "Templates/SharedPointer.h"
#include "ToolMenu.h"
#include "ToolMenuContext.h"
#include "ToolMenuDelegates.h"
#include "ToolMenus.h"
#include "ToolMenuSection.h"
#include "TweeningUtilsCommands.h"

#define LOCTEXT_NAMESPACE "SequencerMarkingMenus"

namespace UE::MarkingMenus::SequencerMenus::Private::Menus
{
	struct FSequencerSlotCommand
	{
		EMarkingMenuSlot Slot;
		TSharedPtr<FUICommandInfo> Command;

		/** Replaces the command's label when set. */
		FText Label;
	};

	static void SequencerMenus_AddSlotCommands(UToolMenu& InMenu, TConstArrayView<FSequencerSlotCommand> InSlotCommands)
	{
		// A section named after a slot places its entry in that direction.
		for (const FSequencerSlotCommand& SlotCommand : InSlotCommands)
		{
			const TAttribute<FText> LabelOverride = SlotCommand.Label.IsEmpty() ? TAttribute<FText>() : TAttribute<FText>(SlotCommand.Label);
			InMenu.AddSection(::LexToString(SlotCommand.Slot)).AddMenuEntry(SlotCommand.Command, LabelOverride);
		}
	}

	struct FInterpolationSlot
	{
		EMarkingMenuSlot Slot;
		TSharedPtr<FUICommandInfo> SequencerCommand;

		/** Null when Curve Editor commands are not registered. */
		TSharedPtr<FUICommandInfo> CurveEditorCommand;
	};

	static void SequencerMenus_AddInterpolationSlot(UToolMenu& InMenu, const FInterpolationSlot& InSlot)
	{
		const TSharedPtr<FUICommandInfo> SequencerCommand = InSlot.SequencerCommand;
		const TSharedPtr<FUICommandInfo> CurveEditorCommand = InSlot.CurveEditorCommand;

		// The block's name differs from the entry's, which is named after the Sequencer command whatever command runs.
		InMenu.AddSection(::LexToString(InSlot.Slot)).AddDynamicEntry(TEXT("InterpolationCommand"), FNewToolMenuSectionDelegate::CreateLambda([SequencerCommand, CurveEditorCommand](FToolMenuSection& InSection)
		{
			if (!SequencerCommand.IsValid())
			{
				return;
			}

			// Only the view under the cursor maps its own command.
			const bool bUseCurveEditorCommand = CurveEditorCommand.IsValid() && InSection.Context.GetActionForCommand(CurveEditorCommand) != nullptr;
			const TSharedPtr<FUICommandInfo>& ChosenCommand = bUseCurveEditorCommand ? CurveEditorCommand : SequencerCommand;
			InSection.AddMenuEntry(SequencerCommand->GetCommandName(), ChosenCommand, SequencerCommand->GetLabel());
		}));
	}

	static UToolMenu* SequencerMenus_RegisterMenu(FName InMenuName)
	{
		// UnregisterOwner strips this module's sections but leaves the menu registered, so a restarted module refills it.
		return UToolMenus::Get()->RegisterMenu(InMenuName, NAME_None, EMultiBoxType::Menu, false);
	}
}

namespace UE::MarkingMenus::SequencerMenus
{
	void RegisterSequencerMarkingMenus()
	{
		using namespace UE::MarkingMenus::SequencerMenus::Private::Menus;

		const FSequencerCommands& Commands = FSequencerCommands::Get();

		if (UToolMenu* MainMenu = SequencerMenus_RegisterMenu(MainMenuName.Resolve()))
		{
			// The step-to-key commands' own labels are long enough that NW and NE overlap.
			const FSequencerSlotCommand SlotCommands[] =
			{
				{ EMarkingMenuSlot::N, Commands.SetKey },
				{ EMarkingMenuSlot::NE, Commands.StepToNextKey, LOCTEXT("NextKeyLabel", "Next Key") },
				{ EMarkingMenuSlot::E, Commands.StepForward },
				{ EMarkingMenuSlot::SE, Commands.JumpToEnd },
				{ EMarkingMenuSlot::S, Commands.ZoomToFit },
				{ EMarkingMenuSlot::SW, Commands.JumpToStart },
				{ EMarkingMenuSlot::W, Commands.StepBackward },
				{ EMarkingMenuSlot::NW, Commands.StepToPreviousKey, LOCTEXT("PreviousKeyLabel", "Previous Key") },
			};
			SequencerMenus_AddSlotCommands(*MainMenu, SlotCommands);

			FToolMenuSection& OverflowSection = MainMenu->AddSection(::LexToString(EMarkingMenuSlot::Overflow));
			OverflowSection.AddMenuEntry(Commands.ToggleShowCurveEditor);
			OverflowSection.AddMenuEntry(Commands.ToggleAutoKeyEnabled);
			OverflowSection.AddMenuEntry(Commands.ToggleIsSnapEnabled);
		}

		if (UToolMenu* InterpolationMenu = SequencerMenus_RegisterMenu(InterpolationMenuName.Resolve()))
		{
			// One menu for both views. The Sequencer command names the entry and gives the label, so customizations
			// keyed on the entry name apply over the Curve Editor too.
			// Without Curve Editor commands (no rendering) every slot is Sequencer-only.
			const FCurveEditorCommands* CurveEditorCommands = FCurveEditorCommands::IsRegistered() ? &FCurveEditorCommands::Get() : nullptr;
			const FInterpolationSlot InterpolationSlots[] =
			{
				{ EMarkingMenuSlot::N, Commands.SetInterpolationCubicSmartAuto, CurveEditorCommands ? CurveEditorCommands->InterpolationCubicSmartAuto : nullptr },
				{ EMarkingMenuSlot::NE, Commands.SetInterpolationCubicAuto, CurveEditorCommands ? CurveEditorCommands->InterpolationCubicAuto : nullptr },
				{ EMarkingMenuSlot::E, Commands.SetInterpolationCubicUser, CurveEditorCommands ? CurveEditorCommands->InterpolationCubicUser : nullptr },
				{ EMarkingMenuSlot::SE, Commands.SetInterpolationCubicBreak, CurveEditorCommands ? CurveEditorCommands->InterpolationCubicBreak : nullptr },
				{ EMarkingMenuSlot::S, Commands.SetInterpolationLinear, CurveEditorCommands ? CurveEditorCommands->InterpolationLinear : nullptr },
				{ EMarkingMenuSlot::SW, Commands.SetInterpolationConstant, CurveEditorCommands ? CurveEditorCommands->InterpolationConstant : nullptr },
				{ EMarkingMenuSlot::W, Commands.ToggleWeightedTangents, CurveEditorCommands ? CurveEditorCommands->InterpolationToggleWeighted : nullptr },
			};
			for (const FInterpolationSlot& InterpolationSlot : InterpolationSlots)
			{
				SequencerMenus_AddInterpolationSlot(*InterpolationMenu, InterpolationSlot);
			}

			// Flatten is Curve Editor-only, so NW is empty over Sequencer, which doesn't map it.
			if (CurveEditorCommands != nullptr)
			{
				InterpolationMenu->AddSection(::LexToString(EMarkingMenuSlot::NW)).AddMenuEntry(
					TEXT("FlattenTangents"), CurveEditorCommands->FlattenTangents, LOCTEXT("InterpolationFlattenLabel", "Flatten"));
			}
		}
	}

	void RegisterSequencerCurveEditorMarkingMenus()
	{
		using namespace UE::MarkingMenus::SequencerMenus::Private::Menus;

		const FCurveEditorCommands& Commands = FCurveEditorCommands::Get();

		if (UToolMenu* MainMenu = SequencerMenus_RegisterMenu(CurveEditorMainMenuName.Resolve()))
		{
			// N opens the Blend Sliders menu and E the shared Key Interpolation menu; the module registers both as the entries' targets.
			// NE, SW and SE stay free.
			AddBlendSlidersSubMenuEntry(MainMenu->AddSection(::LexToString(EMarkingMenuSlot::N)));
			MainMenu->AddSection(::LexToString(EMarkingMenuSlot::E)).AddSubMenu(
				CurveEditorTangentsEntryName.Resolve(),
				LOCTEXT("CurveEditorTangentsLabel", "Tangents"),
				LOCTEXT("CurveEditorTangentsTooltip", "Opens the Key Interpolation marking menu"),
				FNewToolMenuChoice(FNewToolMenuDelegate()));

			// The Euler filter is promoted by the Curve Editor, so it has no static command.
			if (const TSharedPtr<FUICommandInfo> EulerCommand = FindEulerFilterCommand())
			{
				MainMenu->AddSection(::LexToString(EMarkingMenuSlot::NW)).AddMenuEntry(TEXT("EulerFilter"), EulerCommand, LOCTEXT("CurveEditorEulerFilterLabel", "Euler Filter"));
			}

			// Short label where the command's own label is unclear.
			const FSequencerSlotCommand SlotCommands[] =
			{
				{ EMarkingMenuSlot::W, Commands.ZoomToFit, LOCTEXT("CurveEditorZoomToFitLabel", "Zoom to Fit") },
				{ EMarkingMenuSlot::S, Commands.SmartSnapKeys },
			};
			SequencerMenus_AddSlotCommands(*MainMenu, SlotCommands);

			MainMenu->AddSection(::LexToString(EMarkingMenuSlot::Overflow)).AddMenuEntry(Commands.BakeCurve);
		}
	}

	void RegisterBlendSlidersMarkingMenu()
	{
		using namespace UE::MarkingMenus::SequencerMenus::Private::Menus;
		using UE::TweeningUtilsEditor::FTweeningUtilsCommands;

		const FTweeningUtilsCommands& Commands = FTweeningUtilsCommands::Get();

		if (UToolMenu* Menu = SequencerMenus_RegisterMenu(BlendSlidersMenuName.Resolve()))
		{
			// A command the context doesn't map is left out when the menu is generated, so a slot or overflow item can be absent.
			const FSequencerSlotCommand SlotCommands[] =
			{
				{ EMarkingMenuSlot::NW, Commands.ToggleOvershootMode },
				{ EMarkingMenuSlot::N, Commands.SetTweenBlendNeighbor },
				{ EMarkingMenuSlot::NE, Commands.SetTweenPushPull },
				{ EMarkingMenuSlot::W, Commands.SetTweenScaleFromNeighborLeft },
				{ EMarkingMenuSlot::E, Commands.SetTweenScaleFromNeighborRight },
				{ EMarkingMenuSlot::SW, Commands.SetTweenBlendToTrajectory },
				{ EMarkingMenuSlot::S, Commands.SetTweenSmoothRough },
				{ EMarkingMenuSlot::SE, Commands.SetTweenBlendEase },
			};
			SequencerMenus_AddSlotCommands(*Menu, SlotCommands);

			FToolMenuSection& OverflowSection = Menu->AddSection(::LexToString(EMarkingMenuSlot::Overflow));
			// The command's own label has a trailing space.
			OverflowSection.AddMenuEntry(Commands.SetControlsToTween, LOCTEXT("BlendSlidersTweenLabel", "Tween"));
			OverflowSection.AddMenuEntry(Commands.SetTweenEasyEase);
			OverflowSection.AddMenuEntry(Commands.SetTweenBlendRelative);
			OverflowSection.AddMenuEntry(Commands.SetTweenTimeOffset);
			OverflowSection.AddMenuEntry(Commands.SetTweenBlendToNoise);
			OverflowSection.AddMenuEntry(Commands.SetTweenBlendToWave);
			OverflowSection.AddMenuEntry(Commands.SetTweenBlendToBuffer);
			OverflowSection.AddMenuEntry(Commands.SetTweenBlendToMirror);
		}
	}

	void AddBlendSlidersSubMenuEntry(FToolMenuSection& InSection)
	{
		using UE::TweeningUtilsEditor::FTweeningUtilsCommands;

		if (!FTweeningUtilsCommands::IsRegistered())
		{
			return;
		}

		// Only CanExecute is bound: the marking menu greys a submenu entry through it and never opens a disabled one.
		// Blend Neighbor is the mode every host of these commands maps, so an unmapped one means the context has no blend sliders.
		// The weak pointer keeps the lambda from calling Get() on commands that were unregistered at shutdown.
		const TWeakPtr<FUICommandInfo> BlendNeighborCommand = FTweeningUtilsCommands::Get().SetTweenBlendNeighbor;
		FToolUIAction Action;
		Action.CanExecuteAction = FToolMenuCanExecuteAction::CreateLambda([BlendNeighborCommand](const FToolMenuContext& InContext)
		{
			const TSharedPtr<FUICommandInfo> Command = BlendNeighborCommand.Pin();
			return Command.IsValid() && InContext.GetActionForCommand(Command) != nullptr;
		});

		InSection.AddSubMenu(
			BlendSlidersEntryName.Resolve(),
			LOCTEXT("BlendSlidersLabel", "Blend Sliders"),
			LOCTEXT("BlendSlidersTooltip", "Opens the Blend Sliders marking menu"),
			FNewToolMenuChoice(FNewToolMenuDelegate()),
			FToolUIActionChoice(Action),
			EUserInterfaceActionType::Button);
	}

	TSharedPtr<FUICommandInfo> FindEulerFilterCommand()
	{
		TSharedPtr<FUICommandInfo> EulerCommand;
		const TSharedPtr<UE::CurveEditor::FPromotedFilterContainer> PromotedFilters = ICurveEditorModule::Get().GetGlobalToolbarPromotedFilters();
		if (PromotedFilters.IsValid())
		{
			PromotedFilters->ForEachFilter([&EulerCommand](UCurveEditorFilterBase& InFilter, const TSharedRef<FUICommandInfo>& InCommand)
			{
				if (InFilter.IsA<UCurveEditorEulerFilter>())
				{
					EulerCommand = InCommand;
				}
			});
		}
		return EulerCommand;
	}
}

#undef LOCTEXT_NAMESPACE
