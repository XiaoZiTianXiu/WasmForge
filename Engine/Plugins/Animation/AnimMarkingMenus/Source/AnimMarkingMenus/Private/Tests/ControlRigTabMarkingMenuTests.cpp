// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimMarkingMenusNames.h"
#include "AnimMarkingMenusTestUtils.h"
#include "Components/ActorComponent.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "ControlRig.h"
#include "ControlRigMarkingMenuUtils.h"
#include "ControlRigTabMarkingMenu.h"
#include "Delegates/IDelegateInstance.h"
#include "EditMode/ControlRigEditMode.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "GameFramework/Actor.h"
#include "Framework/Commands/InputChord.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "HAL/IConsoleManager.h"
#include "IMarkingMenusModule.h"
#include "InputCoreTypes.h"
#include "MarkingMenuLayout.h"
#include "MarkingMenusLevelEditorNames.h"
#include "MarkingMenuTypes.h"
#include "Misc/ScopeExit.h"
#include "Selection.h"
#include "SLevelViewport.h"
#include "Templates/SharedPointer.h"
#include "Templates/Tuple.h"
#include "Textures/SlateIcon.h"
#include "ToolMenuContext.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtrTemplates.h"

namespace UE::AnimMarkingMenus::Tests::TabMenu
{
	/**
	 * Sets the Tab marking menu CVar for the scope and restores the previous value on destruction. It sets from the
	 * console like the manual checklist does, because a code-priority Set is rejected after a console Set.
	 */
	struct FScopedTabCVar
	{
		explicit FScopedTabCVar(bool bInValue)
			: CVar(IConsoleManager::Get().FindConsoleVariable(Private::UseTabMarkingMenuCVarName))
		{
			if (CVar != nullptr)
			{
				bPreviousValue = CVar->GetBool();
				CVar->Set(bInValue, ECVF_SetByConsole);
			}
		}

		~FScopedTabCVar()
		{
			if (CVar != nullptr)
			{
				CVar->Set(bPreviousValue, ECVF_SetByConsole);
			}
		}

		FScopedTabCVar(const FScopedTabCVar&) = delete;
		FScopedTabCVar& operator=(const FScopedTabCVar&) = delete;

		bool IsValid() const
		{
			return CVar != nullptr;
		}

	private:
		IConsoleVariable* CVar = nullptr;
		bool bPreviousValue = false;
	};

	/**
	 * Clears the level editor's actor and component selection and every rig's control selection for the scope, so the
	 * classic Tab menu has nothing selected to act on, and restores the selection on destruction.
	 */
	struct FScopedEmptySelection
	{
		explicit FScopedEmptySelection(FControlRigEditMode& InMode)
		{
			// Saved before the actor selection is cleared, because Control Rig can deselect controls when actors are deselected.
			for (UControlRig* ControlRig : InMode.GetControlRigsArray(false))
			{
				if (ControlRig != nullptr)
				{
					SelectedControls.Emplace(ControlRig, ControlRig->CurrentControlSelection());
				}
			}

			if (GEditor == nullptr)
			{
				return;
			}

			TArray<AActor*> Actors;
			GEditor->GetSelectedActors()->GetSelectedObjects<AActor>(Actors);
			SelectedActors.Append(Actors);

			TArray<UActorComponent*> Components;
			GEditor->GetSelectedComponents()->GetSelectedObjects<UActorComponent>(Components);
			SelectedComponents.Append(Components);

			GEditor->SelectNone(/*bNoteSelectionChange*/ true, /*bDeselectBSPSurfs*/ false, /*WarnAboutManyActors*/ false);
			for (const TPair<TWeakObjectPtr<UControlRig>, TArray<FName>>& RigControls : SelectedControls)
			{
				if (UControlRig* ControlRig = RigControls.Key.Get())
				{
					ControlRig->ClearControlSelection();
				}
			}
		}

		~FScopedEmptySelection()
		{
			if (GEditor != nullptr)
			{
				for (const TWeakObjectPtr<AActor>& WeakActor : SelectedActors)
				{
					if (AActor* Actor = WeakActor.Get())
					{
						GEditor->SelectActor(Actor, /*bInSelected*/ true, /*bNotify*/ false);
					}
				}
				for (const TWeakObjectPtr<UActorComponent>& WeakComponent : SelectedComponents)
				{
					if (UActorComponent* Component = WeakComponent.Get())
					{
						GEditor->SelectComponent(Component, /*bInSelected*/ true, /*bNotify*/ false);
					}
				}
				GEditor->NoteSelectionChange();
			}

			for (const TPair<TWeakObjectPtr<UControlRig>, TArray<FName>>& RigControls : SelectedControls)
			{
				if (UControlRig* ControlRig = RigControls.Key.Get())
				{
					for (const FName& ControlName : RigControls.Value)
					{
						ControlRig->SelectControl(ControlName, true);
					}
				}
			}
		}

		FScopedEmptySelection(const FScopedEmptySelection&) = delete;
		FScopedEmptySelection& operator=(const FScopedEmptySelection&) = delete;

	private:
		TArray<TPair<TWeakObjectPtr<UControlRig>, TArray<FName>>> SelectedControls;
		TArray<TWeakObjectPtr<AActor>> SelectedActors;
		TArray<TWeakObjectPtr<UActorComponent>> SelectedComponents;
	};

	/** The Overflow item for Tab..., or null when the layout has none. */
	static const FMarkingMenuItem* FindClassicTabMenuItem(const FMarkingMenuLayout& InLayout)
	{
		return InLayout.Overflow.FindByPredicate([](const FMarkingMenuItem& InItem)
		{
			return InItem.EntryName == FName("ClassicTabMenu");
		});
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FControlRigTabTriggerUsesSpacePickerChordTest,
	"Editor.MarkingMenus.ControlRig.TabTriggerUsesSpacePickerChord",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigTabTriggerUsesSpacePickerChordTest::RunTest(const FString& InParameters)
{
	using namespace UE::AnimMarkingMenus;

	const FMarkingMenuTrigger Trigger = Private::MakeControlRigTabTrigger();
	TestEqual(TEXT("Trigger name"), Trigger.Name, ControlRigTriggerName.Resolve());
	TestEqual(TEXT("Provider name"), Trigger.ProviderName, UE::MarkingMenus::LevelEditor::ProviderName.Resolve());
	TestEqual(TEXT("Menu name"), Trigger.MenuName, ControlRigMenuName.Resolve());
	TestTrue(TEXT("The trigger is key-only"), Trigger.MouseButton == EKeys::Invalid);
	TestTrue(TEXT("A tap passes Tab through"), Trigger.TapBehavior == EMarkingMenuTapBehavior::PassThrough);

	if (TestTrue(TEXT("The trigger has a command"), Trigger.Command.IsValid()))
	{
		TestTrue(TEXT("The command's default chord is Tab"), Trigger.Command->GetDefaultChord(EMultipleKeyBindingIndex::Primary).Key == EKeys::Tab);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FControlRigTabMenuEmptyOutsideAnimationModeTest,
	"Editor.MarkingMenus.ControlRig.TabMenuEmptyOutsideAnimationMode",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigTabMenuEmptyOutsideAnimationModeTest::RunTest(const FString& InParameters)
{
	using namespace UE::AnimMarkingMenus;

	const TSharedPtr<SLevelViewport> Viewport = Tests::FindLevelViewport();
	if (!Viewport.IsValid())
	{
		AddWarning(TEXT("Requires the Level Editor UI"));
		return true;
	}

	const Tests::FScopedControlRigMode ScopedMode(false);

	const FToolMenuContext Context = Tests::MakeViewportMenuContext(Viewport.ToSharedRef());
	const FMarkingMenuLayout Layout = Tests::GenerateLayout(ControlRigMenuName.Resolve(), Context);
	TestTrue(TEXT("The menu is empty while Animation mode is inactive"), Layout.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FControlRigTabMenuResolvesInAnimationModeTest,
	"Editor.MarkingMenus.ControlRig.TabMenuResolvesInAnimationMode",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigTabMenuResolvesInAnimationModeTest::RunTest(const FString& InParameters)
{
	using namespace UE::AnimMarkingMenus;

	const TSharedPtr<SLevelViewport> Viewport = Tests::FindLevelViewport();
	if (!Viewport.IsValid())
	{
		AddWarning(TEXT("Requires the Level Editor UI"));
		return true;
	}

	const Tests::TabMenu::FScopedTabCVar ScopedCVar(true);
	if (!ScopedCVar.IsValid())
	{
		AddError(TEXT("The Tab marking menu CVar does not exist"));
		return false;
	}

	const Tests::FScopedControlRigMode ScopedMode;

	const FToolMenuContext Context = Tests::MakeViewportMenuContext(Viewport.ToSharedRef());
	const FMarkingMenuLayout Layout = Tests::GenerateLayout(ControlRigMenuName.Resolve(), Context);

	Tests::ExpectBoundSlot(*this, Layout, EMarkingMenuSlot::NW, "SaveWholePose", TEXT("Tab NW"));
	Tests::ExpectBoundSlot(*this, Layout, EMarkingMenuSlot::N, "SelectAllControls", TEXT("Tab N"));
	Tests::ExpectBoundSlot(*this, Layout, EMarkingMenuSlot::NE, "PastePose", TEXT("Tab NE"));
	Tests::ExpectBoundSlot(*this, Layout, EMarkingMenuSlot::W, "SelectMirroredControls", TEXT("Tab W"));
	Tests::ExpectBoundSlot(*this, Layout, EMarkingMenuSlot::E, "TogglePivotMode", TEXT("Tab E"));

	// Control Rig maps TogglePivotMode without a CanExecute, so a bound one shows this is the pivot entry.
	const FMarkingMenuItem* PivotItem = Layout.GetSlotItem(EMarkingMenuSlot::E);
	const TSharedPtr<FUICommandInfo> PivotCommand = Private::FindControlRigCommand("TogglePivotMode");
	TestTrue(TEXT("Toggle Pivot Mode command exists"), PivotCommand.IsValid());
	if (PivotItem != nullptr && PivotCommand.IsValid())
	{
		TestFalse(TEXT("Tab E is not a submenu"), PivotItem->bIsSubMenu);
		TestEqual(TEXT("Tab E label"), PivotItem->Label.ToString(), PivotCommand->GetLabel().ToString());
		TestTrue(TEXT("Tab E can-execute is bound"), PivotItem->Action.CanExecuteAction.IsBound());
		TestTrue(TEXT("Toggle Pivot Mode shows its check state"), PivotItem->Action.GetActionCheckState.IsBound());
	}
	Tests::ExpectBoundSlot(*this, Layout, EMarkingMenuSlot::SW, "AddMirroredControlsToSelection", TEXT("Tab SW"));
	Tests::ExpectBoundSlot(*this, Layout, EMarkingMenuSlot::S, "ZeroTransforms", TEXT("Tab S"));
	Tests::ExpectBoundSlot(*this, Layout, EMarkingMenuSlot::SE, "SetAnimLayerPassthroughKey", TEXT("Tab SE"));

	const FMarkingMenuItem* SWItem = Layout.GetSlotItem(EMarkingMenuSlot::SW);
	if (SWItem != nullptr)
	{
		TestEqual(TEXT("Tab SW label"), SWItem->Label.ToString(), FString(TEXT("Add Mirrored Controls")));
	}
	const FMarkingMenuItem* SEItem = Layout.GetSlotItem(EMarkingMenuSlot::SE);
	if (SEItem != nullptr)
	{
		TestEqual(TEXT("Tab SE label"), SEItem->Label.ToString(), FString(TEXT("Set Anim Layer Passthrough")));
	}

	const FName OverflowEntryNames[] =
	{
		"ClassicTabMenu",
		"MirrorSelectedControls",
		"ToggleAllManipulators",
		"ToggleMotionTrails",
	};
	const int32 OverflowEntryCount = UE_ARRAY_COUNT(OverflowEntryNames);
	if (!TestEqual(TEXT("Overflow entry count"), Layout.Overflow.Num(), OverflowEntryCount))
	{
		return false;
	}
	for (int32 Index = 0; Index < OverflowEntryCount; ++Index)
	{
		TestEqual(*FString::Printf(TEXT("Overflow entry %d name"), Index), Layout.Overflow[Index].EntryName, OverflowEntryNames[Index]);
		TestTrue(*FString::Printf(TEXT("Overflow entry %d action is bound"), Index), Layout.Overflow[Index].Action.ExecuteAction.IsBound());
	}

	const FMarkingMenuItem& ClassicTabMenuItem = Layout.Overflow[0];
	TestEqual(TEXT("Classic Tab menu label"), ClassicTabMenuItem.Label.ToString(), FString(TEXT("Tab...")));
	TestTrue(TEXT("Tab... has a can-execute check"), ClassicTabMenuItem.Action.CanExecuteAction.IsBound());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FControlRigTabMenuEmptyWhenCVarOffTest,
	"Editor.MarkingMenus.ControlRig.TabMenuEmptyWhenCVarOff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigTabMenuEmptyWhenCVarOffTest::RunTest(const FString& InParameters)
{
	using namespace UE::AnimMarkingMenus;

	const TSharedPtr<SLevelViewport> Viewport = Tests::FindLevelViewport();
	if (!Viewport.IsValid())
	{
		AddWarning(TEXT("Requires the Level Editor UI"));
		return true;
	}

	const Tests::TabMenu::FScopedTabCVar ScopedCVar(false);
	if (!ScopedCVar.IsValid())
	{
		AddError(TEXT("The Tab marking menu CVar does not exist"));
		return false;
	}

	const Tests::FScopedControlRigMode ScopedMode;

	const FToolMenuContext Context = Tests::MakeViewportMenuContext(Viewport.ToSharedRef());
	const FMarkingMenuLayout Layout = Tests::GenerateLayout(ControlRigMenuName.Resolve(), Context);
	TestTrue(TEXT("The menu is empty while the CVar is off"), Layout.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FControlRigTabMenuEntryFollowsClassicTabMenuTest,
	"Editor.MarkingMenus.ControlRig.TabMenuEntryFollowsClassicTabMenu",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigTabMenuEntryFollowsClassicTabMenuTest::RunTest(const FString& InParameters)
{
	using namespace UE::AnimMarkingMenus;

	const TSharedPtr<SLevelViewport> Viewport = Tests::FindLevelViewport();
	if (!Viewport.IsValid())
	{
		AddWarning(TEXT("Requires the Level Editor UI"));
		return true;
	}

	const Tests::TabMenu::FScopedTabCVar ScopedCVar(true);
	if (!ScopedCVar.IsValid())
	{
		AddError(TEXT("The Tab marking menu CVar does not exist"));
		return false;
	}

	const Tests::FScopedControlRigMode ScopedMode;
	FControlRigEditMode* Mode = Private::FindActiveControlRigEditMode(*Viewport);
	TestNotNull(TEXT("Animation mode is active"), Mode);
	if (Mode == nullptr)
	{
		return false;
	}

	const Tests::TabMenu::FScopedEmptySelection ScopedSelection(*Mode);
	const FToolMenuContext Context = Tests::MakeViewportMenuContext(Viewport.ToSharedRef());

	// With nothing selected the classic Tab menu has nothing to show, unless an extension adds entries without a selection.
	{
		const FMarkingMenuLayout Layout = Tests::GenerateLayout(ControlRigMenuName.Resolve(), Context);
		const FMarkingMenuItem* ClassicTabMenuItem = Tests::TabMenu::FindClassicTabMenuItem(Layout);
		TestNotNull(TEXT("The Overflow list has Tab..."), ClassicTabMenuItem);
		if (ClassicTabMenuItem == nullptr)
		{
			return false;
		}
		TestFalse(TEXT("Tab... is greyed with nothing selected"), ClassicTabMenuItem->IsEnabled());
	}

	const FDelegateHandle ExtensionHandle = FControlRigEditMode::OnExtendTabMenu().AddLambda([](FMenuBuilder& InMenuBuilder, FControlRigEditMode&)
	{
		InMenuBuilder.AddMenuEntry(FText::FromString(TEXT("Test Entry")), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([]() {})));
	});
	ON_SCOPE_EXIT
	{
		FControlRigEditMode::OnExtendTabMenu().Remove(ExtensionHandle);
	};

	{
		const FMarkingMenuLayout Layout = Tests::GenerateLayout(ControlRigMenuName.Resolve(), Context);
		const FMarkingMenuItem* ClassicTabMenuItem = Tests::TabMenu::FindClassicTabMenuItem(Layout);
		TestNotNull(TEXT("The Overflow list still has Tab..."), ClassicTabMenuItem);
		if (ClassicTabMenuItem == nullptr)
		{
			return false;
		}
		TestTrue(TEXT("Tab... is enabled while a Tab menu extension adds an entry"), ClassicTabMenuItem->IsEnabled());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigSuggestsControlRigCommandsTest, "Editor.MarkingMenus.ControlRig.SuggestsControlRigCommands", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FControlRigSuggestsControlRigCommandsTest::RunTest(const FString& Parameters)
{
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
		const TArray<FName> Contexts = IMarkingMenusModule::Get().GetSuggestedCommandContexts(MenuName);
		TestTrue(*FString::Printf(TEXT("%s suggests ControlRigEditMode"), *MenuName.ToString()), Contexts.Contains(FName("ControlRigEditMode")));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
