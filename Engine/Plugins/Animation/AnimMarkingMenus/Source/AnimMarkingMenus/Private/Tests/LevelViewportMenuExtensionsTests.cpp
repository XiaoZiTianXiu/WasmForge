// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimMarkingMenusNames.h"
#include "AnimMarkingMenusTestUtils.h"
#include "Containers/UnrealString.h"
#include "ControlRigMarkingMenuUtils.h"
#include "EditMode/ControlRigEditMode.h"
#include "EditorModeManager.h"
#include "EditorViewportCommands.h"
#include "Framework/Commands/InputBindingManager.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Framework/Commands/UICommandList.h"
#include "IMarkingMenusModule.h"
#include "InputCoreTypes.h"
#include "MarkingMenuLayout.h"
#include "MarkingMenusLevelEditorContext.h"
#include "MarkingMenusLevelEditorNames.h"
#include "MarkingMenusSequencerNames.h"
#include "MarkingMenuTypes.h"
#include "SLevelViewport.h"
#include "Templates/SharedPointer.h"
#include "Toolkits/BaseToolkit.h"
#include "ToolMenu.h"
#include "ToolMenuContext.h"
#include "ToolMenuEntry.h"
#include "ToolMenuOwner.h"
#include "ToolMenuSection.h"
#include "ToolMenus.h"
#include "UObject/NameTypes.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FControlRigFrameSelectedReplacesViewportEntriesTest,
	"Editor.MarkingMenus.ControlRig.FrameSelectedReplacesViewportEntries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigFrameSelectedReplacesViewportEntriesTest::RunTest(const FString& InParameters)
{
	using namespace UE::AnimMarkingMenus;
	using namespace UE::MarkingMenus::LevelEditor;

	const TSharedPtr<SLevelViewport> Viewport = Tests::FindLevelViewport();
	if (!Viewport.IsValid())
	{
		AddWarning(TEXT("Requires the Level Editor UI"));
		return true;
	}

	const TSharedPtr<FUICommandInfo>& FocusCommand = FEditorViewportCommands::Get().FocusViewportToSelection;
	if (!TestTrue(TEXT("The focus command exists"), FocusCommand.IsValid()))
	{
		return false;
	}

	const FToolMenuContext Context = Tests::MakeViewportMenuContext(Viewport.ToSharedRef());

	struct FFrameSelectedPlace
	{
		FName MenuName;
		EMarkingMenuSlot Slot;
		const TCHAR* Label;
	};
	const FFrameSelectedPlace Places[] =
	{
		{ NavigationMenuName.Resolve(), EMarkingMenuSlot::SE, TEXT("Navigation SE") },
	};

	for (const FFrameSelectedPlace& Place : Places)
	{
		const FString Label = Place.Label;
		UToolMenu* GeneratedMenu = UToolMenus::Get()->GenerateMenu(Place.MenuName, Context);
		TestNotNull(*FString::Printf(TEXT("%ls menu generates"), *Label), GeneratedMenu);
		if (GeneratedMenu == nullptr)
		{
			return false;
		}

		const FToolMenuSection* Section = GeneratedMenu->FindSection(::LexToString(Place.Slot));
		const FToolMenuEntry* Entry = Section != nullptr ? Section->FindEntry(FocusCommand->GetCommandName()) : nullptr;
		TestNotNull(*FString::Printf(TEXT("%ls Frame Selected entry exists"), *Label), Entry);
		if (Entry != nullptr)
		{
			TestTrue(*FString::Printf(TEXT("%ls Frame Selected entry is owned by the bridge"), *Label), Entry->Owner == FToolMenuOwner(UE::AnimMarkingMenus::OwnerName.Resolve()));
		}

		const FMarkingMenuLayout Layout = Tests::GenerateLayout(Place.MenuName, Context);
		Tests::ExpectBoundSlot(*this, Layout, Place.Slot, FocusCommand->GetCommandName(), Label);
	}

	// Cameras SW now holds Bookmarks or a sequence entry, so the bridge must not put Frame Selected back there.
	const FMarkingMenuLayout CamerasLayout = Tests::GenerateLayout(CamerasMenuName.Resolve(), Context);
	if (const FMarkingMenuItem* CamerasSouthWest = CamerasLayout.GetSlotItem(EMarkingMenuSlot::SW))
	{
		TestNotEqual(TEXT("Cameras SW is not Frame Selected"), CamerasSouthWest->EntryName, FocusCommand->GetCommandName());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FControlRigFrameSelectedFallsBackWithoutSelectedControlsTest,
	"Editor.MarkingMenus.ControlRig.FrameSelectedFallsBackWithoutSelectedControls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigFrameSelectedFallsBackWithoutSelectedControlsTest::RunTest(const FString& InParameters)
{
	using namespace UE::AnimMarkingMenus;
	using namespace UE::MarkingMenus::LevelEditor;

	const TSharedPtr<SLevelViewport> Viewport = Tests::FindLevelViewport();
	if (!Viewport.IsValid())
	{
		AddWarning(TEXT("Requires the Level Editor UI"));
		return true;
	}

	const Tests::FScopedControlRigMode ScopedMode;

	const FControlRigEditMode* Mode = Private::FindActiveControlRigEditMode(*Viewport);
	const TSharedPtr<FUICommandInfo> FrameSelectionCommand = Private::FindControlRigCommand("FrameSelection");
	TestNotNull(TEXT("Animation mode is active"), Mode);
	TestTrue(TEXT("The FrameSelection command exists"), FrameSelectionCommand.IsValid());
	if (Mode == nullptr || !FrameSelectionCommand.IsValid())
	{
		return false;
	}

	const TSharedPtr<FUICommandList> ModeBindings = Mode->GetCommandBindings();
	if (!TestTrue(TEXT("The mode has command bindings"), ModeBindings.IsValid()))
	{
		return false;
	}

	// FrameSelection can execute whenever any rig element is selected, e.g. after a manual session, and then the actor fallback is not reachable.
	if (ModeBindings->CanExecuteAction(FrameSelectionCommand.ToSharedRef()))
	{
		AddWarning(TEXT("Control Rig controls are selected, so the actor fallback cannot be tested"));
		return true;
	}

	const FToolMenuContext Context = Tests::MakeViewportMenuContext(Viewport.ToSharedRef());
	const FMarkingMenuLayout Layout = Tests::GenerateLayout(NavigationMenuName.Resolve(), Context);
	const FMarkingMenuItem* Item = Layout.GetSlotItem(EMarkingMenuSlot::SE);
	TestNotNull(TEXT("Navigation SE item exists"), Item);
	if (Item != nullptr)
	{
		TestTrue(TEXT("Frame Selected stays enabled so it can frame actors"), Item->IsEnabled());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FControlRigBaseEntriesHiddenOutsideAnimationModeTest,
	"Editor.MarkingMenus.ControlRig.BaseEntriesHiddenOutsideAnimationMode",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigBaseEntriesHiddenOutsideAnimationModeTest::RunTest(const FString& InParameters)
{
	using namespace UE::AnimMarkingMenus;
	using namespace UE::MarkingMenus::LevelEditor;

	const TSharedPtr<SLevelViewport> Viewport = Tests::FindLevelViewport();
	if (!Viewport.IsValid())
	{
		AddWarning(TEXT("Requires the Level Editor UI"));
		return true;
	}

	const Tests::FScopedControlRigMode ScopedMode(false);

	const FToolMenuContext Context = Tests::MakeViewportMenuContext(Viewport.ToSharedRef());
	const FMarkingMenuLayout NavigationLayout = Tests::GenerateLayout(NavigationMenuName.Resolve(), Context);
	TestNull(TEXT("Navigation N is empty"), NavigationLayout.GetSlotItem(EMarkingMenuSlot::N));
	TestNull(TEXT("Navigation NW is empty"), NavigationLayout.GetSlotItem(EMarkingMenuSlot::NW));
	TestNull(TEXT("Navigation NE is empty"), NavigationLayout.GetSlotItem(EMarkingMenuSlot::NE));
	TestNull(TEXT("Navigation W is empty"), NavigationLayout.GetSlotItem(EMarkingMenuSlot::W));
	TestNull(TEXT("Navigation E is empty"), NavigationLayout.GetSlotItem(EMarkingMenuSlot::E));
	TestNull(TEXT("Navigation SW is empty"), NavigationLayout.GetSlotItem(EMarkingMenuSlot::SW));
	TestEqual(TEXT("Navigation Overflow count"), NavigationLayout.Overflow.Num(), 0);

	const FMarkingMenuLayout TranslateLayout = Tests::GenerateLayout(TranslateMenuName.Resolve(), Context);
	TestNull(TEXT("Translate S is empty"), TranslateLayout.GetSlotItem(EMarkingMenuSlot::S));
	TestNull(TEXT("Translate SW is empty"), TranslateLayout.GetSlotItem(EMarkingMenuSlot::SW));

	const FMarkingMenuLayout ScaleLayout = Tests::GenerateLayout(ScaleMenuName.Resolve(), Context);
	TestNull(TEXT("Scale S is empty"), ScaleLayout.GetSlotItem(EMarkingMenuSlot::S));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FControlRigBaseEntriesInAnimationModeTest,
	"Editor.MarkingMenus.ControlRig.BaseEntriesInAnimationMode",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigBaseEntriesInAnimationModeTest::RunTest(const FString& InParameters)
{
	using namespace UE::AnimMarkingMenus;
	using namespace UE::MarkingMenus::LevelEditor;

	const TSharedPtr<SLevelViewport> Viewport = Tests::FindLevelViewport();
	if (!Viewport.IsValid())
	{
		AddWarning(TEXT("Requires the Level Editor UI"));
		return true;
	}

	const Tests::FScopedControlRigMode ScopedMode;

	// The level viewport provider appends the active modes' command lists, and the Blend Sliders entry resolves its tween commands through them.
	FToolMenuContext Context = Tests::MakeViewportMenuContext(Viewport.ToSharedRef());
	AppendModeCommandLists(GLevelEditorModeTools(), Context);

	const FMarkingMenuLayout NavigationLayout = Tests::GenerateLayout(NavigationMenuName.Resolve(), Context);
	Tests::ExpectBoundSlot(*this, NavigationLayout, EMarkingMenuSlot::W, "TogglePivotMode", TEXT("Navigation W"));

	// Control Rig maps TogglePivotMode without a CanExecute, so a bound one shows this is the pivot entry.
	const FMarkingMenuItem* PivotItem = NavigationLayout.GetSlotItem(EMarkingMenuSlot::W);
	const TSharedPtr<FUICommandInfo> PivotCommand = Private::FindControlRigCommand("TogglePivotMode");
	TestTrue(TEXT("Toggle Pivot Mode command exists"), PivotCommand.IsValid());
	if (PivotItem != nullptr && PivotCommand.IsValid())
	{
		TestFalse(TEXT("Navigation W is not a submenu"), PivotItem->bIsSubMenu);
		TestEqual(TEXT("Navigation W label"), PivotItem->Label.ToString(), PivotCommand->GetLabel().ToString());
		TestTrue(TEXT("Navigation W can-execute is bound"), PivotItem->Action.CanExecuteAction.IsBound());
		TestTrue(TEXT("Toggle Pivot Mode shows its check state"), PivotItem->Action.GetActionCheckState.IsBound());
	}
	Tests::ExpectBoundSlot(*this, NavigationLayout, EMarkingMenuSlot::E, "ToggleMotionTrails", TEXT("Navigation E"));

	// These commands are mapped on the toolkit's command list, which the mode may not have yet.
	FControlRigEditMode* Mode = Private::FindActiveControlRigEditMode(*Viewport);
	TestNotNull(TEXT("Animation mode is active"), Mode);

	struct FToolkitSlot
	{
		EMarkingMenuSlot Slot;
		const TCHAR* CommandName;
		const TCHAR* SlotLabel;
	};
	const FToolkitSlot ToolkitSlots[] =
	{
		{ EMarkingMenuSlot::N, TEXT("OpenConstraintsTab"), TEXT("Navigation N") },
		{ EMarkingMenuSlot::NW, TEXT("OpenSpacesTab"), TEXT("Navigation NW") },
		{ EMarkingMenuSlot::NE, TEXT("OpenSnapperTab"), TEXT("Navigation NE") },
	};
	for (const FToolkitSlot& ToolkitSlot : ToolkitSlots)
	{
		const FName CommandName(ToolkitSlot.CommandName);
		const TSharedPtr<FUICommandInfo> Command = Private::FindControlRigCommand(CommandName);
		TestTrue(*FString::Printf(TEXT("The %s command exists"), ToolkitSlot.CommandName), Command.IsValid());

		bool bToolkitMapsCommand = false;
		if (Mode != nullptr && Command.IsValid())
		{
			const TSharedPtr<FModeToolkit> Toolkit = Mode->GetToolkit();
			if (Toolkit.IsValid())
			{
				const TSharedPtr<FUICommandList> ToolkitCommands = Toolkit->GetToolkitCommands();
				bToolkitMapsCommand = ToolkitCommands.IsValid() && ToolkitCommands->IsActionMapped(Command);
			}
		}

		if (bToolkitMapsCommand)
		{
			Tests::ExpectBoundSlot(*this, NavigationLayout, ToolkitSlot.Slot, CommandName, ToolkitSlot.SlotLabel);
		}
		else
		{
			AddWarning(FString::Printf(TEXT("The Control Rig toolkit does not map %s, so %s cannot be tested"), ToolkitSlot.CommandName, ToolkitSlot.SlotLabel));
		}
	}

	// SW holds the Blend Sliders submenu. The tween commands are mapped on the mode's own bindings, and TweeningUtils is not a bridge dependency, so the command is found by name.
	const TSharedPtr<FUICommandInfo> BlendNeighborCommand = FInputBindingManager::Get().FindCommandInContext(
		UE::MarkingMenus::SequencerMenus::TweeningCommandContextName.Resolve(), FName("SetTweenBlendNeighbor"));
	if (!BlendNeighborCommand.IsValid())
	{
		AddWarning(TEXT("The TweeningUtils commands are not registered, so Navigation SW cannot be tested"));
	}
	else
	{
		const FMarkingMenuItem* BlendSlidersItem = NavigationLayout.GetSlotItem(EMarkingMenuSlot::SW);
		TestNotNull(TEXT("Navigation SW item exists"), BlendSlidersItem);
		if (BlendSlidersItem != nullptr)
		{
			TestEqual(TEXT("Navigation SW entry name"), BlendSlidersItem->EntryName, UE::MarkingMenus::SequencerMenus::BlendSlidersEntryName.Resolve());
			TestTrue(TEXT("Navigation SW is a submenu"), BlendSlidersItem->bIsSubMenu);
			TestEqual(TEXT("Navigation SW opens the Blend Sliders menu"), BlendSlidersItem->SubMenuName, UE::MarkingMenus::SequencerMenus::BlendSlidersMenuName.Resolve());

			TSharedPtr<FUICommandList> ModeBindings;
			if (Mode != nullptr)
			{
				ModeBindings = Mode->GetCommandBindings();
			}
			if (ModeBindings.IsValid() && ModeBindings->IsActionMapped(BlendNeighborCommand))
			{
				TestNotNull(TEXT("The context resolves SetTweenBlendNeighbor through the mode command lists"), Context.GetActionForCommand(BlendNeighborCommand));
				TestTrue(TEXT("Navigation SW is enabled while the mode maps the blend slider commands"), BlendSlidersItem->IsEnabled());
			}
			else
			{
				AddWarning(TEXT("The Control Rig mode does not map SetTweenBlendNeighbor, so the enabled state of Navigation SW cannot be tested"));
			}
		}
	}

	// The constraints commands are mapped on a command list that the toolkit list appends, so the whole list is searched.
	TSharedPtr<FUICommandList> ConstraintsToolkitCommands;
	if (Mode != nullptr)
	{
		const TSharedPtr<FModeToolkit> ConstraintsToolkit = Mode->GetToolkit();
		if (ConstraintsToolkit.IsValid())
		{
			ConstraintsToolkitCommands = ConstraintsToolkit->GetToolkitCommands();
		}
	}

	struct FConstraintEntry
	{
		const TCHAR* CommandName;
		const TCHAR* Label;
	};
	const FConstraintEntry ConstraintEntries[] =
	{
		{ TEXT("CreateConstraint"), TEXT("Add Constraint") },
		{ TEXT("Bake"), TEXT("Bake Constraint") },
		{ TEXT("ToggleCycle"), TEXT("Toggle Cycle") },
	};
	const int32 ConstraintCount = UE_ARRAY_COUNT(ConstraintEntries);
	bool bToolkitMapsConstraints = ConstraintsToolkitCommands.IsValid();
	for (const FConstraintEntry& ConstraintEntry : ConstraintEntries)
	{
		const TSharedPtr<FUICommandInfo> Command = Private::FindControlRigConstraintsCommand(FName(ConstraintEntry.CommandName));
		TestTrue(*FString::Printf(TEXT("The %s constraints command exists"), ConstraintEntry.CommandName), Command.IsValid());
		if (!Command.IsValid() || !ConstraintsToolkitCommands.IsValid() || ConstraintsToolkitCommands->GetActionForCommand(Command) == nullptr)
		{
			bToolkitMapsConstraints = false;
		}
	}

	if (bToolkitMapsConstraints)
	{
		TestEqual(TEXT("Navigation Overflow holds the three constraint commands"), NavigationLayout.Overflow.Num(), ConstraintCount);
		if (NavigationLayout.Overflow.Num() == ConstraintCount)
		{
			for (int32 Index = 0; Index < ConstraintCount; ++Index)
			{
				const FMarkingMenuItem& OverflowItem = NavigationLayout.Overflow[Index];
				TestEqual(*FString::Printf(TEXT("Navigation Overflow %d entry name"), Index), OverflowItem.EntryName, FName(ConstraintEntries[Index].CommandName));
				TestEqual(*FString::Printf(TEXT("Navigation Overflow %d label"), Index), OverflowItem.Label.ToString(), FString(ConstraintEntries[Index].Label));
			}
		}
	}
	else
	{
		AddWarning(TEXT("The Control Rig toolkit does not map the constraints commands, so Navigation Overflow cannot be tested"));
	}

	const FName TransformMenuNames[] = { TranslateMenuName.Resolve(), RotateMenuName.Resolve(), ScaleMenuName.Resolve() };
	for (const FName MenuName : TransformMenuNames)
	{
		const FMarkingMenuLayout Layout = Tests::GenerateLayout(MenuName, Context);
		const FString MenuLabel = MenuName.ToString();
		TestNull(*(MenuLabel + TEXT(" S is empty")), Layout.GetSlotItem(EMarkingMenuSlot::S));
		TestNull(*(MenuLabel + TEXT(" SW is empty")), Layout.GetSlotItem(EMarkingMenuSlot::SW));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FControlRigBlendSlidersViewportTriggerTest,
	"Editor.MarkingMenus.ControlRig.BlendSlidersViewportTrigger",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigBlendSlidersViewportTriggerTest::RunTest(const FString& InParameters)
{
	using namespace UE::AnimMarkingMenus;

	const TArray<FMarkingMenuTrigger> Triggers = IMarkingMenusModule::Get().GetTriggers();
	const FMarkingMenuTrigger* Trigger = Triggers.FindByPredicate([](const FMarkingMenuTrigger& InTrigger)
	{
		return InTrigger.Name == LevelViewportBlendSlidersTriggerName.Resolve();
	});
	TestNotNull(TEXT("The Blend Sliders viewport trigger is registered"), Trigger);
	if (Trigger == nullptr)
	{
		return false;
	}

	TestEqual(TEXT("Provider name"), Trigger->ProviderName, UE::MarkingMenus::LevelEditor::ProviderName.Resolve());
	TestEqual(TEXT("Menu name"), Trigger->MenuName, UE::MarkingMenus::SequencerMenus::BlendSlidersMenuName.Resolve());
	TestFalse(TEXT("The trigger has no command, so it has no key of its own"), Trigger->Command.IsValid());
	TestTrue(TEXT("The trigger has no mouse button"), Trigger->MouseButton == EKeys::Invalid);
	TestTrue(TEXT("A tap passes through"), Trigger->TapBehavior == EMarkingMenuTapBehavior::PassThrough);
	TestEqual(TEXT("Display name"), Trigger->DisplayName.ToString(), FString(TEXT("Blend Sliders")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
