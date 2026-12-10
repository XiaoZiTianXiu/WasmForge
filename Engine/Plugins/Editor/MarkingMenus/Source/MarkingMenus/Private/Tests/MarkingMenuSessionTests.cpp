// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Framework/Commands/UIAction.h"
#include "Input/MarkingMenuInputHost.h"
#include "Input/MarkingMenuSession.h"
#include "Internationalization/Text.h"
#include "Layout/MarkingMenuGeometry.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenuLayout.h"
#include "MarkingMenuTypes.h"
#include "Math/Vector2D.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "Templates/UniquePtr.h"
#include "Tests/MarkingMenuTestUtils.h"
#include "Textures/SlateIcon.h"
#include "ToolMenu.h"
#include "ToolMenuContext.h"
#include "ToolMenuDelegates.h"
#include "ToolMenuEntry.h"
#include "ToolMenuSection.h"
#include "UObject/NameTypes.h"

namespace UE::MarkingMenus::Tests::Session
{
	/** N holds enabled "Up", E holds "Off" whose CanExecute is false, S is empty. */
	static void PopulateSessionTestMenu(UToolMenu& InMenu)
	{
		InMenu.AddSection("N").AddMenuEntry("Up", FText::FromString(TEXT("Up")), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([]() {})));
		InMenu.AddSection("E").AddMenuEntry(
			"Off",
			FText::FromString(TEXT("Off")),
			FText::GetEmpty(),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([]() {}), FCanExecuteAction::CreateLambda([]() { return false; })));
	}

	/** N holds submenu "More". With bInAddEntry its delegate adds section E holding "Inner"; otherwise the submenu is empty. */
	static void AddSessionTestSubMenu(UToolMenu& InMenu, bool bInAddEntry)
	{
		InMenu.AddSection("N").AddSubMenu(
			"More",
			FText::FromString(TEXT("More")),
			FText::GetEmpty(),
			FNewToolMenuChoice(FNewToolMenuDelegate::CreateLambda([bInAddEntry](UToolMenu* InSubMenu)
			{
				if (bInAddEntry && InSubMenu != nullptr)
				{
					InSubMenu->AddSection("E").AddMenuEntry("Inner", FText::FromString(TEXT("Inner")), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([]() {})));
				}
			})));
	}

	/** Auto layout with E0..E8: the radial slots take E0..E7 and E8 is the only Overflow row. */
	static void PopulateSessionOverflowMenu(UToolMenu& InMenu)
	{
		FToolMenuSection& Section = InMenu.AddSection("Main");
		for (int32 Index = 0; Index < 9; ++Index)
		{
			const FName EntryName(*FString::Printf(TEXT("E%d"), Index));
			Section.AddMenuEntry(EntryName, FText::FromName(EntryName), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([]() {})));
		}
	}

	/** Invocation at screen (100,100) with the given DPI scale. */
	static FMarkingMenuInvocation MakeSessionTestInvocation(float InDPIScale)
	{
		FMarkingMenuInvocation Invocation;
		Invocation.ScreenPosition = FVector2f(100.0f, 100.0f);
		Invocation.DPIScale = InDPIScale;
		return Invocation;
	}

	/** Null, with a test error, when the menu fails to generate. */
	static TUniquePtr<FMarkingMenuSession> MakeSessionTestSession(FAutomationTestBase& InTest, const FScopedTestMenu& InMenu, float InDPIScale)
	{
		UToolMenu* GeneratedMenu = InMenu.Generate(FToolMenuContext());
		if (GeneratedMenu == nullptr)
		{
			InTest.AddError(TEXT("GenerateMenu returned null."));
			return nullptr;
		}
		return MakeUnique<FMarkingMenuSession>(MakeSessionTestInvocation(InDPIScale), GeneratedMenu, UE::MarkingMenus::ResolveLayout(*GeneratedMenu), FMarkingMenuInputSettings(), 0.0);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionDPIScaleConvertsScreenDeltaTest, "Editor.MarkingMenus.Session.DPIScaleConvertsScreenDelta", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionDPIScaleConvertsScreenDeltaTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FScopedTestMenu Menu("MarkingMenusTest.Session.DPIScaleConvertsScreenDelta", &PopulateSessionTestMenu);
	const TUniquePtr<FMarkingMenuSession> Session = MakeSessionTestSession(*this, Menu, 2.0f);
	if (!Session.IsValid())
	{
		return false;
	}

	Session->UpdateCursor(FVector2f(100.0f, 60.0f), 0.05);
	TestNull(TEXT("20 Slate units is inside the selection radius"), Session->GetSelectableItem());

	Session->UpdateCursor(FVector2f(100.0f, 40.0f), 0.06);
	const FMarkingMenuItem* Item = Session->GetSelectableItem();
	if (TestNotNull(TEXT("30 Slate units selects N"), Item))
	{
		TestEqual(TEXT("Entry"), Item->EntryName, FName("Up"));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionDisabledSlotNotSelectableTest, "Editor.MarkingMenus.Session.DisabledSlotNotSelectable", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionDisabledSlotNotSelectableTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FScopedTestMenu Menu("MarkingMenusTest.Session.DisabledSlotNotSelectable", &PopulateSessionTestMenu);
	const TUniquePtr<FMarkingMenuSession> Session = MakeSessionTestSession(*this, Menu, 1.0f);
	if (!Session.IsValid())
	{
		return false;
	}

	Session->UpdateCursor(FVector2f(140.0f, 100.0f), 0.05);
	TestNull(TEXT("Disabled E is not selectable"), Session->GetSelectableItem());
	TestFalse(TEXT("Disabled E is not highlighted"), Session->GetViewState()->HighlightedSlot.IsSet());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionViewStateCarriesCheckedStateTest, "Editor.MarkingMenus.Session.ViewStateCarriesCheckedState", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionViewStateCarriesCheckedStateTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	bool bChecked = false;
	const FScopedTestMenu Menu("MarkingMenusTest.Session.ViewStateCarriesCheckedState", [&bChecked](UToolMenu& InMenu)
	{
		InMenu.AddSection("N").AddMenuEntry(
			"Toggle",
			FText::FromString(TEXT("Toggle")),
			FText::GetEmpty(),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([]() {}), FCanExecuteAction(), FIsActionChecked::CreateLambda([&bChecked]() { return bChecked; })));
	});
	const TUniquePtr<FMarkingMenuSession> Session = MakeSessionTestSession(*this, Menu, 1.0f);
	if (!Session.IsValid())
	{
		return false;
	}

	const int32 SlotIndex = static_cast<int32>(EMarkingMenuSlot::N);
	Session->Tick(0.1);
	TestTrue(TEXT("N is in the view state"), Session->GetViewState()->Slots[SlotIndex].IsSet());
	if (Session->GetViewState()->Slots[SlotIndex].IsSet())
	{
		TestFalse(TEXT("Unchecked at first"), Session->GetViewState()->Slots[SlotIndex]->bChecked);
	}

	bChecked = true;
	Session->Tick(0.2);
	if (Session->GetViewState()->Slots[SlotIndex].IsSet())
	{
		TestTrue(TEXT("Checked after the action reports checked"), Session->GetViewState()->Slots[SlotIndex]->bChecked);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionEmptySlotNotSelectableTest, "Editor.MarkingMenus.Session.EmptySlotNotSelectable", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionEmptySlotNotSelectableTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FScopedTestMenu Menu("MarkingMenusTest.Session.EmptySlotNotSelectable", &PopulateSessionTestMenu);
	const TUniquePtr<FMarkingMenuSession> Session = MakeSessionTestSession(*this, Menu, 1.0f);
	if (!Session.IsValid())
	{
		return false;
	}

	Session->UpdateCursor(FVector2f(100.0f, 140.0f), 0.05);
	TestNull(TEXT("Empty S is not selectable"), Session->GetSelectableItem());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionViewStateMirrorsLayoutAndModeTest, "Editor.MarkingMenus.Session.ViewStateMirrorsLayoutAndMode", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionViewStateMirrorsLayoutAndModeTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FScopedTestMenu Menu("MarkingMenusTest.Session.ViewStateMirrorsLayoutAndMode", &PopulateSessionTestMenu);
	const TUniquePtr<FMarkingMenuSession> Session = MakeSessionTestSession(*this, Menu, 1.0f);
	if (!Session.IsValid())
	{
		return false;
	}

	const TSharedRef<const FMarkingMenuViewState> ViewState = Session->GetViewState();
	TestFalse(TEXT("Initially hidden"), ViewState->bMenuVisible);

	const TOptional<FMarkingMenuViewItem>& North = ViewState->Slots[static_cast<int32>(EMarkingMenuSlot::N)];
	if (TestTrue(TEXT("N is set"), North.IsSet()))
	{
		TestEqual(TEXT("N label"), North->Label.ToString(), FString(TEXT("Up")));
		TestTrue(TEXT("N enabled"), North->bEnabled);
	}

	const TOptional<FMarkingMenuViewItem>& East = ViewState->Slots[static_cast<int32>(EMarkingMenuSlot::E)];
	if (TestTrue(TEXT("E is set"), East.IsSet()))
	{
		TestFalse(TEXT("E disabled"), East->bEnabled);
	}
	TestFalse(TEXT("S is unset"), ViewState->Slots[static_cast<int32>(EMarkingMenuSlot::S)].IsSet());

	Session->Tick(0.2);
	TestTrue(TEXT("Visible after the hold delay"), ViewState->bMenuVisible);

	Session->UpdateCursor(FVector2f(100.0f, 60.0f), 0.25);
	TestTrue(TEXT("N highlighted"), ViewState->HighlightedSlot.IsSet() && ViewState->HighlightedSlot.GetValue() == EMarkingMenuSlot::N);
	TestTrue(TEXT("Cursor"), ViewState->CursorScreen == FVector2f(100.0f, 60.0f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionSubMenuOpensWhenCrossingRadiusTest, "Editor.MarkingMenus.Session.SubMenuOpensWhenCrossingRadius", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionSubMenuOpensWhenCrossingRadiusTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FScopedTestMenu Menu("MarkingMenusTest.Session.SubMenuOpensWhenCrossingRadius", [](UToolMenu& InMenu) { AddSessionTestSubMenu(InMenu, true); });
	const TUniquePtr<FMarkingMenuSession> Session = MakeSessionTestSession(*this, Menu, 1.0f);
	if (!Session.IsValid())
	{
		return false;
	}

	Session->UpdateCursor(FVector2f(100.0f, 60.0f), 0.05);
	TestNull(TEXT("Submenu items are not selectable"), Session->GetSelectableItem());
	TestTrue(TEXT("40 out does not open the submenu"), Session->GetViewState()->OriginScreen == FVector2f(100.0f, 100.0f));

	Session->UpdateCursor(FVector2f(100.0f, 30.0f), 0.06);
	TestTrue(TEXT("70 out opens the submenu at the cursor"), Session->GetViewState()->OriginScreen == FVector2f(100.0f, 30.0f));

	Session->UpdateCursor(FVector2f(140.0f, 30.0f), 0.07);
	const FMarkingMenuItem* Item = Session->GetSelectableItem();
	if (TestNotNull(TEXT("E of the submenu is selectable"), Item))
	{
		TestEqual(TEXT("Entry"), Item->EntryName, FName("Inner"));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionDisabledSubMenuDoesNotOpenTest, "Editor.MarkingMenus.Session.DisabledSubMenuDoesNotOpen", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionDisabledSubMenuDoesNotOpenTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FScopedTestMenu Menu("MarkingMenusTest.Session.DisabledSubMenuDoesNotOpen", [](UToolMenu& InMenu)
	{
		InMenu.AddSection("N").AddSubMenu(
			"More",
			FText::FromString(TEXT("More")),
			FText::GetEmpty(),
			FNewToolMenuChoice(FNewToolMenuDelegate::CreateLambda([](UToolMenu* InSubMenu)
			{
				if (InSubMenu != nullptr)
				{
					InSubMenu->AddSection("E").AddMenuEntry("Inner", FText::FromString(TEXT("Inner")), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([]() {})));
				}
			})),
			FToolUIActionChoice(FUIAction(FExecuteAction(), FCanExecuteAction::CreateLambda([]() { return false; }))),
			EUserInterfaceActionType::Button);
	});
	const TUniquePtr<FMarkingMenuSession> Session = MakeSessionTestSession(*this, Menu, 1.0f);
	if (!Session.IsValid())
	{
		return false;
	}

	Session->UpdateCursor(FVector2f(100.0f, 30.0f), 0.06);
	TestTrue(TEXT("70 out does not open a disabled submenu"), Session->GetViewState()->OriginScreen == FVector2f(100.0f, 100.0f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionSubMenuKeepsLeftDeadZoneTest, "Editor.MarkingMenus.Session.SubMenuKeepsLeftDeadZone", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionSubMenuKeepsLeftDeadZoneTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FScopedTestMenu Menu("MarkingMenusTest.Session.SubMenuKeepsLeftDeadZone", [](UToolMenu& InMenu) { AddSessionTestSubMenu(InMenu, true); });
	const TUniquePtr<FMarkingMenuSession> Session = MakeSessionTestSession(*this, Menu, 1.0f);
	if (!Session.IsValid())
	{
		return false;
	}

	// A single move, so the restarted gesture never sees the cursor leave its own dead zone.
	Session->UpdateCursor(FVector2f(100.0f, 30.0f), 0.05);
	TestTrue(TEXT("70 out opens the submenu at the cursor"), Session->GetViewState()->OriginScreen == FVector2f(100.0f, 30.0f));
	TestTrue(TEXT("Has left the dead zone after the submenu opened"), Session->HasLeftDeadZone());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionSubMenuFromVisualStartsVisualTest, "Editor.MarkingMenus.Session.SubMenuFromVisualStartsVisual", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionSubMenuFromVisualStartsVisualTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FScopedTestMenu Menu("MarkingMenusTest.Session.SubMenuFromVisualStartsVisual", [](UToolMenu& InMenu) { AddSessionTestSubMenu(InMenu, true); });
	const TUniquePtr<FMarkingMenuSession> Session = MakeSessionTestSession(*this, Menu, 1.0f);
	if (!Session.IsValid())
	{
		return false;
	}

	Session->Tick(0.25);
	TestTrue(TEXT("Visual after the hold delay"), Session->IsMenuVisible());

	Session->UpdateCursor(FVector2f(100.0f, 30.0f), 0.3);
	TestTrue(TEXT("Submenu opened"), Session->GetViewState()->OriginScreen == FVector2f(100.0f, 30.0f));
	TestTrue(TEXT("Submenu is drawn at once"), Session->IsMenuVisible());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionEmptySubMenuKeepsMenuTest, "Editor.MarkingMenus.Session.EmptySubMenuKeepsMenu", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionEmptySubMenuKeepsMenuTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FScopedTestMenu Menu("MarkingMenusTest.Session.EmptySubMenuKeepsMenu", [](UToolMenu& InMenu)
	{
		AddSessionTestSubMenu(InMenu, false);
		InMenu.AddSection("E").AddMenuEntry("Up", FText::FromString(TEXT("Up")), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([]() {})));
	});
	const TUniquePtr<FMarkingMenuSession> Session = MakeSessionTestSession(*this, Menu, 1.0f);
	if (!Session.IsValid())
	{
		return false;
	}

	Session->UpdateCursor(FVector2f(100.0f, 30.0f), 0.05);
	TestTrue(TEXT("An empty submenu does not replace the menu"), Session->GetViewState()->OriginScreen == FVector2f(100.0f, 100.0f));

	Session->UpdateCursor(FVector2f(140.0f, 100.0f), 0.06);
	const FMarkingMenuItem* Item = Session->GetSelectableItem();
	if (TestNotNull(TEXT("The parent's E is still selectable"), Item))
	{
		TestEqual(TEXT("Entry"), Item->EntryName, FName("Up"));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionOverflowRowSelectableInVisualModeTest, "Editor.MarkingMenus.Session.OverflowRowSelectableInVisualMode", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionOverflowRowSelectableInVisualModeTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FScopedTestMenu Menu("MarkingMenusTest.Session.OverflowRowSelectableInVisualMode", &PopulateSessionOverflowMenu);
	const TUniquePtr<FMarkingMenuSession> Session = MakeSessionTestSession(*this, Menu, 1.0f);
	if (!Session.IsValid())
	{
		return false;
	}

	Session->Tick(0.25);
	Session->UpdateCursor(FVector2f(100.0f, 100.0f + UE::MarkingMenus::GetOverflowRowCenter(0).Y), 0.3);
	const FMarkingMenuItem* Item = Session->GetSelectableItem();
	if (TestNotNull(TEXT("The Overflow row is selectable"), Item))
	{
		TestEqual(TEXT("Entry"), Item->EntryName, FName("E8"));
	}

	const TSharedRef<const FMarkingMenuViewState> ViewState = Session->GetViewState();
	TestTrue(TEXT("Row 0 is highlighted"), ViewState->HighlightedOverflowRow.IsSet() && ViewState->HighlightedOverflowRow.GetValue() == 0);
	TestFalse(TEXT("No radial slot is highlighted"), ViewState->HighlightedSlot.IsSet());
	TestEqual(TEXT("Overflow in the view state"), ViewState->Overflow.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionOverflowNotSelectableInMarkingModeTest, "Editor.MarkingMenus.Session.OverflowNotSelectableInMarkingMode", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionOverflowNotSelectableInMarkingModeTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FScopedTestMenu Menu("MarkingMenusTest.Session.OverflowNotSelectableInMarkingMode", &PopulateSessionOverflowMenu);
	const TUniquePtr<FMarkingMenuSession> Session = MakeSessionTestSession(*this, Menu, 1.0f);
	if (!Session.IsValid())
	{
		return false;
	}

	Session->UpdateCursor(FVector2f(100.0f, 100.0f + UE::MarkingMenus::GetOverflowRowCenter(0).Y), 0.05);
	TestFalse(TEXT("Still marking"), Session->IsMenuVisible());
	const FMarkingMenuItem* Item = Session->GetSelectableItem();
	if (TestNotNull(TEXT("The S radial item is selected"), Item))
	{
		TestEqual(TEXT("Entry"), Item->EntryName, FName("E2"));
	}
	TestFalse(TEXT("No Overflow row is highlighted"), Session->GetViewState()->HighlightedOverflowRow.IsSet());
	return true;
}

namespace UE::MarkingMenus::Tests::Session
{
	/** S holds submenu "More", whose E holds "Inner"; the Overflow section holds "Row", the only Overflow row. */
	static void SessionTest_PopulateSubMenuBehindOverflow(UToolMenu& InMenu)
	{
		InMenu.AddSection("S").AddSubMenu(
			"More",
			FText::FromString(TEXT("More")),
			FText::GetEmpty(),
			FNewToolMenuChoice(FNewToolMenuDelegate::CreateLambda([](UToolMenu* InSubMenu)
			{
				if (InSubMenu != nullptr)
				{
					InSubMenu->AddSection("E").AddMenuEntry("Inner", FText::FromString(TEXT("Inner")), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([]() {})));
				}
			})));
		InMenu.AddSection("Overflow").AddMenuEntry("Row", FText::FromString(TEXT("Row")), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([]() {})));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionOverflowRowBlocksSubMenuBehindItTest, "Editor.MarkingMenus.Session.OverflowRowBlocksSubMenuBehindIt", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionOverflowRowBlocksSubMenuBehindItTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FScopedTestMenu Menu("MarkingMenusTest.Session.OverflowRowBlocksSubMenuBehindIt", &SessionTest_PopulateSubMenuBehindOverflow);

	// The middle of Overflow row 0 straight down is also past the submenu radius in S.
	const FVector2f RowPosition(100.0f, 100.0f + UE::MarkingMenus::GetOverflowRowCenter(0).Y);
	{
		const TUniquePtr<FMarkingMenuSession> Session = MakeSessionTestSession(*this, Menu, 1.0f);
		if (!Session.IsValid())
		{
			return false;
		}

		Session->Tick(0.25);
		Session->UpdateCursor(RowPosition, 0.3);
		TestTrue(TEXT("The submenu behind the row did not open"), Session->GetViewState()->OriginScreen == FVector2f(100.0f, 100.0f));

		const FMarkingMenuItem* Item = Session->GetSelectableItem();
		TestNotNull(TEXT("The Overflow row is selectable"), Item);
		if (Item != nullptr)
		{
			TestEqual(TEXT("Entry"), Item->EntryName, FName("Row"));
		}
		const TSharedRef<const FMarkingMenuViewState> ViewState = Session->GetViewState();
		TestTrue(TEXT("Row 0 is highlighted"), ViewState->HighlightedOverflowRow.IsSet() && ViewState->HighlightedOverflowRow.GetValue() == 0);
	}
	{
		// Rows are not drawn in marking mode, so the same spot opens the submenu: the row is what kept it closed above.
		const TUniquePtr<FMarkingMenuSession> Session = MakeSessionTestSession(*this, Menu, 1.0f);
		if (!Session.IsValid())
		{
			return false;
		}

		Session->UpdateCursor(RowPosition, 0.05);
		TestTrue(TEXT("Control: in marking mode the submenu opens at the cursor"), Session->GetViewState()->OriginScreen == RowPosition);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionSubMenuUsesLayoutResolverTest, "Editor.MarkingMenus.Session.SubMenuUsesLayoutResolver", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionSubMenuUsesLayoutResolverTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FScopedTestMenu Menu("MarkingMenusTest.Session.SubMenuUsesLayoutResolver", [](UToolMenu& InMenu) { AddSessionTestSubMenu(InMenu, true); });
	UToolMenu* GeneratedMenu = Menu.Generate(FToolMenuContext());
	if (GeneratedMenu == nullptr)
	{
		AddError(TEXT("GenerateMenu returned null."));
		return false;
	}

	FMarkingMenuEntryOverride Override;
	Override.EntryName = "Inner";
	Override.Slot = EMarkingMenuSlot::W;
	FMarkingMenuCustomization Customization;
	Customization.Overrides.Add(Override);

	int32 ResolverCalls = 0;
	const TFunction<FMarkingMenuLayout(const UToolMenu&)> Resolver = [&ResolverCalls, &Customization](const UToolMenu& InSubMenu)
	{
		++ResolverCalls;
		return UE::MarkingMenus::ResolveLayout(InSubMenu, &Customization);
	};
	FMarkingMenuSession Session(MakeSessionTestInvocation(1.0f), GeneratedMenu, UE::MarkingMenus::ResolveLayout(*GeneratedMenu), FMarkingMenuInputSettings(), 0.0, false, Resolver);

	Session.UpdateCursor(FVector2f(100.0f, 60.0f), 0.05);
	Session.UpdateCursor(FVector2f(100.0f, 30.0f), 0.06);
	TestEqual(TEXT("The resolver ran once for the submenu"), ResolverCalls, 1);

	const TSharedRef<const FMarkingMenuViewState> ViewState = Session.GetViewState();
	const TOptional<FMarkingMenuViewItem>& WestItem = ViewState->Slots[static_cast<int32>(EMarkingMenuSlot::W)];
	if (TestTrue(TEXT("W holds an item"), WestItem.IsSet()))
	{
		TestEqual(TEXT("Inner moved to W"), WestItem.GetValue().Label.ToString(), FString(TEXT("Inner")));
	}
	return true;
}

namespace UE::MarkingMenus::Tests::Session
{
	/** A Marking Menu user entry in InSlot that opens InSubMenu. */
	static FMarkingMenuUserEntry SessionTest_MakeMenuEntry(FName InName, EMarkingMenuSlot InSlot, FName InSubMenu)
	{
		FMarkingMenuUserEntry Entry;
		Entry.Name = InName;
		Entry.Slot = InSlot;
		Entry.ActionType = EMarkingMenuUserActionType::Menu;
		Entry.SubMenu = InSubMenu;
		return Entry;
	}

	static FMarkingMenuCustomization SessionTest_MakeCustomization(FName InMenuName, const FMarkingMenuUserEntry& InEntry)
	{
		FMarkingMenuCustomization Customization;
		Customization.MenuName = InMenuName;
		Customization.UserEntries.Add(InEntry);
		return Customization;
	}

	/** Lays out a menu as the input processor does: the customization with a matching MenuName, and custom when listed. */
	static FMarkingMenuLayout SessionTest_ResolveLayout(const UToolMenu& InMenu, const TArray<FMarkingMenuCustomization>& InCustomizations, const TArray<FName>& InCustomMenuNames)
	{
		const FName MenuName = InMenu.GetMenuName();
		const FMarkingMenuCustomization* Customization = InCustomizations.FindByPredicate([MenuName](const FMarkingMenuCustomization& InCandidate)
		{
			return InCandidate.MenuName == MenuName;
		});
		return UE::MarkingMenus::ResolveLayout(InMenu, Customization, InCustomMenuNames.Contains(MenuName));
	}

	/** An empty registered menu, which only a custom menu's user entries can fill. */
	static void SessionTest_PopulateEmptyMenu(UToolMenu& InMenu)
	{
		InMenu.AddSection("Main").AddSeparator("Separator");
	}

	/** The label shown in InSlot, or an empty string when the slot is empty. */
	static FString SessionTest_GetSlotLabel(const FMarkingMenuViewState& InViewState, EMarkingMenuSlot InSlot)
	{
		const TOptional<FMarkingMenuViewItem>& Item = InViewState.Slots[static_cast<int32>(InSlot)];
		return Item.IsSet() ? Item.GetValue().Label.ToString() : FString();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionMenuEntryOpensTargetTest, "Editor.MarkingMenus.Session.MenuEntryOpensTarget", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionMenuEntryOpensTargetTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FName RootName("MarkingMenusTest.Session.MenuEntryOpensTarget.Root");
	const FName TargetName("MarkingMenusTest.Session.MenuEntryOpensTarget.Target");

	TArray<FMarkingMenuTrigger> Triggers;
	Triggers.Add(MakeTestMenuTrigger("MarkingMenusTest.Session.MenuEntryOpensTarget.Trigger", TargetName, FText::FromString(TEXT("Target"))));
	const FScopedTestTriggers ScopedTriggers(Triggers);

	const FScopedTestMenu RootMenu(RootName, &SessionTest_PopulateEmptyMenu);
	const FScopedTestMenu TargetMenu(TargetName, [](UToolMenu& InMenu)
	{
		InMenu.AddSection("W").AddMenuEntry("Inner", FText::FromString(TEXT("Inner")), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([]() {})));
	});
	UToolMenu* GeneratedMenu = RootMenu.Generate(FToolMenuContext());
	if (GeneratedMenu == nullptr)
	{
		AddError(TEXT("GenerateMenu returned null."));
		return false;
	}

	TArray<FMarkingMenuCustomization> Customizations;
	Customizations.Add(SessionTest_MakeCustomization(RootName, SessionTest_MakeMenuEntry("Open", EMarkingMenuSlot::N, TargetName)));
	TArray<FName> CustomMenuNames;
	CustomMenuNames.Add(RootName);

	const TFunction<FMarkingMenuLayout(const UToolMenu&)> Resolver = [&Customizations, &CustomMenuNames](const UToolMenu& InMenu)
	{
		return SessionTest_ResolveLayout(InMenu, Customizations, CustomMenuNames);
	};
	FMarkingMenuSession Session(MakeSessionTestInvocation(1.0f), GeneratedMenu, Resolver(*GeneratedMenu), FMarkingMenuInputSettings(), 0.0, false, Resolver);

	TestEqual(TEXT("The root shows the Marking Menu entry in N"), SessionTest_GetSlotLabel(*Session.GetViewState(), EMarkingMenuSlot::N), FString(TEXT("Target")));

	Session.UpdateCursor(FVector2f(100.0f, 60.0f), 0.05);
	Session.UpdateCursor(FVector2f(100.0f, 30.0f), 0.06);
	TestEqual(TEXT("The target's entry is in W"), SessionTest_GetSlotLabel(*Session.GetViewState(), EMarkingMenuSlot::W), FString(TEXT("Inner")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionMenuEntryChainsThroughMenusTest, "Editor.MarkingMenus.Session.MenuEntryChainsThroughMenus", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionMenuEntryChainsThroughMenusTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FName MenuNameA("MarkingMenusTest.Session.MenuEntryChainsThroughMenus.A");
	const FName MenuNameB("MarkingMenusTest.Session.MenuEntryChainsThroughMenus.B");

	TArray<FMarkingMenuTrigger> Triggers;
	Triggers.Add(MakeTestMenuTrigger("MarkingMenusTest.Session.MenuEntryChainsThroughMenus.TriggerA", MenuNameA, FText::FromString(TEXT("Menu A"))));
	Triggers.Add(MakeTestMenuTrigger("MarkingMenusTest.Session.MenuEntryChainsThroughMenus.TriggerB", MenuNameB, FText::FromString(TEXT("Menu B"))));
	const FScopedTestTriggers ScopedTriggers(Triggers);

	const FScopedTestMenu MenuA(MenuNameA, &SessionTest_PopulateEmptyMenu);
	const FScopedTestMenu MenuB(MenuNameB, &SessionTest_PopulateEmptyMenu);
	UToolMenu* GeneratedMenu = MenuA.Generate(FToolMenuContext());
	if (GeneratedMenu == nullptr)
	{
		AddError(TEXT("GenerateMenu returned null."));
		return false;
	}

	TArray<FMarkingMenuCustomization> Customizations;
	Customizations.Add(SessionTest_MakeCustomization(MenuNameA, SessionTest_MakeMenuEntry("ToB", EMarkingMenuSlot::N, MenuNameB)));
	Customizations.Add(SessionTest_MakeCustomization(MenuNameB, SessionTest_MakeMenuEntry("ToA", EMarkingMenuSlot::S, MenuNameA)));
	TArray<FName> CustomMenuNames;
	CustomMenuNames.Add(MenuNameA);
	CustomMenuNames.Add(MenuNameB);

	const TFunction<FMarkingMenuLayout(const UToolMenu&)> Resolver = [&Customizations, &CustomMenuNames](const UToolMenu& InMenu)
	{
		return SessionTest_ResolveLayout(InMenu, Customizations, CustomMenuNames);
	};
	FMarkingMenuSession Session(MakeSessionTestInvocation(1.0f), GeneratedMenu, Resolver(*GeneratedMenu), FMarkingMenuInputSettings(), 0.0, false, Resolver);

	Session.UpdateCursor(FVector2f(100.0f, 60.0f), 0.05);
	Session.UpdateCursor(FVector2f(100.0f, 30.0f), 0.06);
	TestEqual(TEXT("B is open: its S entry leads to A"), SessionTest_GetSlotLabel(*Session.GetViewState(), EMarkingMenuSlot::S), FString(TEXT("Menu A")));

	// The gesture restarted at the cursor, so S is measured from (100,30).
	Session.UpdateCursor(FVector2f(100.0f, 70.0f), 0.07);
	Session.UpdateCursor(FVector2f(100.0f, 100.0f), 0.08);
	TestEqual(TEXT("A is open again: its N entry leads to B"), SessionTest_GetSlotLabel(*Session.GetViewState(), EMarkingMenuSlot::N), FString(TEXT("Menu B")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionMenuEntryWithEmptyTargetKeepsMenuTest, "Editor.MarkingMenus.Session.MenuEntryWithEmptyTargetKeepsMenu", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionMenuEntryWithEmptyTargetKeepsMenuTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FName RootName("MarkingMenusTest.Session.MenuEntryWithEmptyTargetKeepsMenu.Root");
	const FName TargetName("MarkingMenusTest.Session.MenuEntryWithEmptyTargetKeepsMenu.Target");

	TArray<FMarkingMenuTrigger> Triggers;
	Triggers.Add(MakeTestMenuTrigger("MarkingMenusTest.Session.MenuEntryWithEmptyTargetKeepsMenu.Trigger", TargetName, FText::FromString(TEXT("Target"))));
	const FScopedTestTriggers ScopedTriggers(Triggers);

	const FScopedTestMenu RootMenu(RootName, &SessionTest_PopulateEmptyMenu);
	const FScopedTestMenu TargetMenu(TargetName, &SessionTest_PopulateEmptyMenu);
	UToolMenu* GeneratedMenu = RootMenu.Generate(FToolMenuContext());
	if (GeneratedMenu == nullptr)
	{
		AddError(TEXT("GenerateMenu returned null."));
		return false;
	}

	TArray<FMarkingMenuCustomization> Customizations;
	Customizations.Add(SessionTest_MakeCustomization(RootName, SessionTest_MakeMenuEntry("Open", EMarkingMenuSlot::N, TargetName)));
	TArray<FName> CustomMenuNames;
	CustomMenuNames.Add(RootName);

	const TFunction<FMarkingMenuLayout(const UToolMenu&)> Resolver = [&Customizations, &CustomMenuNames](const UToolMenu& InMenu)
	{
		return SessionTest_ResolveLayout(InMenu, Customizations, CustomMenuNames);
	};
	FMarkingMenuSession Session(MakeSessionTestInvocation(1.0f), GeneratedMenu, Resolver(*GeneratedMenu), FMarkingMenuInputSettings(), 0.0, false, Resolver);

	Session.UpdateCursor(FVector2f(100.0f, 60.0f), 0.05);
	Session.UpdateCursor(FVector2f(100.0f, 30.0f), 0.06);

	const TSharedRef<const FMarkingMenuViewState> ViewState = Session.GetViewState();
	const TOptional<FMarkingMenuViewItem>& NorthItem = ViewState->Slots[static_cast<int32>(EMarkingMenuSlot::N)];
	if (TestTrue(TEXT("N still holds the Marking Menu entry"), NorthItem.IsSet()))
	{
		TestTrue(TEXT("It is a submenu item"), NorthItem.GetValue().bIsSubMenu);
		TestEqual(TEXT("Label"), NorthItem.GetValue().Label.ToString(), FString(TEXT("Target")));
	}
	return true;
}

namespace UE::MarkingMenus::Tests::Session
{
	/** NE enabled "Diag", E enabled "Side", SE disabled "Dim". */
	static void PopulateSessionHoverMenu(UToolMenu& InMenu)
	{
		InMenu.AddSection("NE").AddMenuEntry("Diag", FText::FromString(TEXT("Diag")), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([]() {})));
		InMenu.AddSection("E").AddMenuEntry("Side", FText::FromString(TEXT("Side")), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([]() {})));
		InMenu.AddSection("SE").AddMenuEntry(
			"Dim",
			FText::FromString(TEXT("Dim")),
			FText::GetEmpty(),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([]() {}), FCanExecuteAction::CreateLambda([]() { return false; })));
	}

	/** Null, with a test error, when the menu fails to generate. */
	static TUniquePtr<FMarkingMenuSession> MakeSessionTestSessionWithSettings(FAutomationTestBase& InTest, const FScopedTestMenu& InMenu, float InDPIScale, const FMarkingMenuInputSettings& InSettings, bool bInStartVisual)
	{
		UToolMenu* GeneratedMenu = InMenu.Generate(FToolMenuContext());
		if (GeneratedMenu == nullptr)
		{
			InTest.AddError(TEXT("GenerateMenu returned null."));
			return nullptr;
		}
		return MakeUnique<FMarkingMenuSession>(MakeSessionTestInvocation(InDPIScale), GeneratedMenu, UE::MarkingMenus::ResolveLayout(*GeneratedMenu), InSettings, 0.0, bInStartVisual);
	}

	/** The center of a slot's box in Slate units from the menu origin. Only meaningful when the slot's box size is not zero. */
	static FVector2f GetSessionTestBoxCenter(const FMarkingMenuViewState& InViewState, EMarkingMenuSlot InSlot)
	{
		const FVector2f Size = InViewState.SlotBoxSizes[static_cast<int32>(InSlot)];
		return UE::MarkingMenus::GetSlotBoxTopLeft(InSlot, Size) + Size * 0.5f;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionHoveredBoxWinsInVisualModeTest, "Editor.MarkingMenus.Session.HoveredBoxWinsInVisualMode", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionHoveredBoxWinsInVisualModeTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FScopedTestMenu Menu("MarkingMenusTest.Session.HoveredBoxWinsInVisualMode", &PopulateSessionHoverMenu);

	for (const float DPIScale : { 1.0f, 2.0f })
	{
		const TUniquePtr<FMarkingMenuSession> Session = MakeSessionTestSessionWithSettings(*this, Menu, DPIScale, FMarkingMenuInputSettings(), true);
		if (!Session.IsValid())
		{
			return false;
		}

		const TSharedRef<const FMarkingMenuViewState> ViewState = Session->GetViewState();
		if (ViewState->SlotBoxSizes[static_cast<int32>(EMarkingMenuSlot::NE)].IsZero())
		{
			AddWarning(TEXT("Requires a Slate renderer"));
			return true;
		}

		// The offset is in Slate units whatever the DPI scale, so the screen position scales with it.
		const FVector2f Origin(100.0f, 100.0f);
		const FVector2f NECenter = GetSessionTestBoxCenter(*ViewState, EMarkingMenuSlot::NE);
		const TOptional<EMarkingMenuSlot> NEDirection = UE::MarkingMenus::GetSlotForOffset(NECenter, 24.0f);
		TestTrue(TEXT("Precondition: the direction of the NE box center is E"), NEDirection.IsSet() && NEDirection.GetValue() == EMarkingMenuSlot::E);

		Session->UpdateCursor(Origin + NECenter * DPIScale, 0.05);
		const FMarkingMenuItem* Item = Session->GetSelectableItem();
		if (TestNotNull(TEXT("The hovered NE box is selectable"), Item))
		{
			TestEqual(TEXT("Entry"), Item->EntryName, FName("Diag"));
		}
		TestTrue(TEXT("NE is highlighted"), ViewState->HighlightedSlot.IsSet() && ViewState->HighlightedSlot.GetValue() == EMarkingMenuSlot::NE);

		const FVector2f SECenter = GetSessionTestBoxCenter(*ViewState, EMarkingMenuSlot::SE);
		const TOptional<EMarkingMenuSlot> SEDirection = UE::MarkingMenus::GetSlotForOffset(SECenter, 24.0f);
		TestTrue(TEXT("Precondition: the direction of the SE box center is E"), SEDirection.IsSet() && SEDirection.GetValue() == EMarkingMenuSlot::E);

		Session->UpdateCursor(Origin + SECenter * DPIScale, 0.06);
		TestNull(TEXT("The disabled SE box selects nothing and does not fall through to E"), Session->GetSelectableItem());
		TestFalse(TEXT("Nothing is highlighted"), ViewState->HighlightedSlot.IsSet());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionStrokeIgnoresBoxesInMarkingModeTest, "Editor.MarkingMenus.Session.StrokeIgnoresBoxesInMarkingMode", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionStrokeIgnoresBoxesInMarkingModeTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FScopedTestMenu Menu("MarkingMenusTest.Session.StrokeIgnoresBoxesInMarkingMode", &PopulateSessionHoverMenu);
	const TUniquePtr<FMarkingMenuSession> Session = MakeSessionTestSessionWithSettings(*this, Menu, 1.0f, FMarkingMenuInputSettings(), false);
	if (!Session.IsValid())
	{
		return false;
	}

	const TSharedRef<const FMarkingMenuViewState> ViewState = Session->GetViewState();
	if (ViewState->SlotBoxSizes[static_cast<int32>(EMarkingMenuSlot::NE)].IsZero())
	{
		AddWarning(TEXT("Requires a Slate renderer"));
		return true;
	}

	// The cursor is inside the NE box, but boxes are not drawn before the hold delay, so only the direction counts.
	Session->UpdateCursor(FVector2f(100.0f, 100.0f) + GetSessionTestBoxCenter(*ViewState, EMarkingMenuSlot::NE), 0.05);
	TestFalse(TEXT("Still marking"), Session->IsMenuVisible());
	const FMarkingMenuItem* Item = Session->GetSelectableItem();
	if (TestNotNull(TEXT("The E direction item is selected"), Item))
	{
		TestEqual(TEXT("Entry"), Item->EntryName, FName("Side"));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionHoveredBoxIgnoredInsideSelectionRadiusTest, "Editor.MarkingMenus.Session.HoveredBoxIgnoredInsideSelectionRadius", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionHoveredBoxIgnoredInsideSelectionRadiusTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FScopedTestMenu Menu("MarkingMenusTest.Session.HoveredBoxIgnoredInsideSelectionRadius", &PopulateSessionHoverMenu);
	FMarkingMenuInputSettings Settings;
	Settings.SelectionRadius = 70.0f;
	const TUniquePtr<FMarkingMenuSession> Session = MakeSessionTestSessionWithSettings(*this, Menu, 1.0f, Settings, true);
	if (!Session.IsValid())
	{
		return false;
	}

	const TSharedRef<const FMarkingMenuViewState> ViewState = Session->GetViewState();
	if (ViewState->SlotBoxSizes[static_cast<int32>(EMarkingMenuSlot::E)].IsZero())
	{
		AddWarning(TEXT("Requires a Slate renderer"));
		return true;
	}

	// Offset (60,0) is inside E's box (its left edge is at 56) but closer to the origin than the selection radius.
	Session->UpdateCursor(FVector2f(160.0f, 100.0f), 0.05);
	TestNull(TEXT("Inside the selection radius nothing is selectable"), Session->GetSelectableItem());
	TestFalse(TEXT("Nothing is highlighted"), ViewState->HighlightedSlot.IsSet());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionHoveredSubMenuBoxOpensTest, "Editor.MarkingMenus.Session.HoveredSubMenuBoxOpens", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionHoveredSubMenuBoxOpensTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FScopedTestMenu Menu("MarkingMenusTest.Session.HoveredSubMenuBoxOpens", [](UToolMenu& InMenu)
	{
		InMenu.AddSection("NE").AddSubMenu(
			"More",
			FText::FromString(TEXT("More")),
			FText::GetEmpty(),
			FNewToolMenuChoice(FNewToolMenuDelegate::CreateLambda([](UToolMenu* InSubMenu)
			{
				if (InSubMenu != nullptr)
				{
					InSubMenu->AddSection("E").AddMenuEntry("Inner", FText::FromString(TEXT("Inner")), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([]() {})));
				}
			})));
	});
	const TUniquePtr<FMarkingMenuSession> Session = MakeSessionTestSessionWithSettings(*this, Menu, 1.0f, FMarkingMenuInputSettings(), true);
	if (!Session.IsValid())
	{
		return false;
	}

	if (Session->GetViewState()->SlotBoxSizes[static_cast<int32>(EMarkingMenuSlot::NE)].IsZero())
	{
		AddWarning(TEXT("Requires a Slate renderer"));
		return true;
	}

	// Offset (42,-20) is inside the NE box and about 46.5 from the origin, short of the 64 submenu radius.
	Session->UpdateCursor(FVector2f(142.0f, 80.0f), 0.05);
	TestTrue(TEXT("Hovering the submenu box opens the submenu at the cursor"), Session->GetViewState()->OriginScreen == FVector2f(142.0f, 80.0f));

	Session->UpdateCursor(FVector2f(182.0f, 80.0f), 0.06);
	const FMarkingMenuItem* Item = Session->GetSelectableItem();
	if (TestNotNull(TEXT("E of the submenu is selectable"), Item))
	{
		TestEqual(TEXT("Entry"), Item->EntryName, FName("Inner"));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionRestingCursorOpensSubMenuWhenMenuAppearsTest, "Editor.MarkingMenus.Session.RestingCursorOpensSubMenuWhenMenuAppears", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionRestingCursorOpensSubMenuWhenMenuAppearsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FScopedTestMenu Menu("MarkingMenusTest.Session.RestingCursorOpensSubMenuWhenMenuAppears", [](UToolMenu& InMenu)
	{
		InMenu.AddSection("NE").AddSubMenu(
			"More",
			FText::FromString(TEXT("More")),
			FText::GetEmpty(),
			FNewToolMenuChoice(FNewToolMenuDelegate::CreateLambda([](UToolMenu* InSubMenu)
			{
				if (InSubMenu != nullptr)
				{
					InSubMenu->AddSection("E").AddMenuEntry("Inner", FText::FromString(TEXT("Inner")), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([]() {})));
				}
			})));
	});
	const TUniquePtr<FMarkingMenuSession> Session = MakeSessionTestSessionWithSettings(*this, Menu, 1.0f, FMarkingMenuInputSettings(), false);
	if (!Session.IsValid())
	{
		return false;
	}

	if (Session->GetViewState()->SlotBoxSizes[static_cast<int32>(EMarkingMenuSlot::NE)].IsZero())
	{
		AddWarning(TEXT("Requires a Slate renderer"));
		return true;
	}

	// Offset (42,-20) is inside the NE box, past the 24 selection radius before the 0.2 s hold delay (marking mode), and short of the 64 submenu radius.
	Session->UpdateCursor(FVector2f(142.0f, 80.0f), 0.05);
	TestFalse(TEXT("The menu is not visible yet"), Session->IsMenuVisible());
	TestTrue(TEXT("The menu is still the original one"), Session->GetViewState()->OriginScreen == FVector2f(100.0f, 100.0f));

	// The stroke paused 0.25 s, longer than the hold delay, so the menu appears with the cursor resting on the box.
	Session->Tick(0.3);
	TestTrue(TEXT("The menu is visible"), Session->IsMenuVisible());
	TestTrue(TEXT("The submenu opened at the cursor without a move"), Session->GetViewState()->OriginScreen == FVector2f(142.0f, 80.0f));

	Session->UpdateCursor(FVector2f(182.0f, 80.0f), 0.31);
	const FMarkingMenuItem* Item = Session->GetSelectableItem();
	if (TestNotNull(TEXT("E of the submenu is selectable"), Item))
	{
		TestEqual(TEXT("Entry"), Item->EntryName, FName("Inner"));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionSubMenuAtSWaitsForRestOverOverflowTest, "Editor.MarkingMenus.Session.SubMenuAtSWaitsForRestOverOverflow", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionSubMenuAtSWaitsForRestOverOverflowTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FScopedTestMenu Menu("MarkingMenusTest.Session.SubMenuAtSWaitsForRestOverOverflow", &SessionTest_PopulateSubMenuBehindOverflow);
	const TUniquePtr<FMarkingMenuSession> Session = MakeSessionTestSessionWithSettings(*this, Menu, 1.0f, FMarkingMenuInputSettings(), true);
	if (!Session.IsValid())
	{
		return false;
	}

	const TSharedRef<const FMarkingMenuViewState> ViewState = Session->GetViewState();
	if (ViewState->SlotBoxSizes[static_cast<int32>(EMarkingMenuSlot::S)].IsZero())
	{
		AddWarning(TEXT("Requires a Slate renderer"));
		return true;
	}

	const FVector2f Origin(100.0f, 100.0f);
	const FVector2f SCenter = GetSessionTestBoxCenter(*ViewState, EMarkingMenuSlot::S);
	Session->UpdateCursor(Origin + SCenter, 0.05);
	TestTrue(TEXT("Touching the S box does not open the submenu while Overflow is below"), ViewState->OriginScreen == Origin);

	Session->Tick(0.2);
	TestTrue(TEXT("0.15 s into the pause is short of the hold delay"), ViewState->OriginScreen == Origin);

	Session->Tick(0.26);
	TestTrue(TEXT("After the hold delay the submenu opens at the cursor"), ViewState->OriginScreen == Origin + SCenter);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionDragThroughSubMenuAtSReachesOverflowTest, "Editor.MarkingMenus.Session.DragThroughSubMenuAtSReachesOverflow", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionDragThroughSubMenuAtSReachesOverflowTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FScopedTestMenu Menu("MarkingMenusTest.Session.DragThroughSubMenuAtSReachesOverflow", &SessionTest_PopulateSubMenuBehindOverflow);
	const TUniquePtr<FMarkingMenuSession> Session = MakeSessionTestSessionWithSettings(*this, Menu, 1.0f, FMarkingMenuInputSettings(), true);
	if (!Session.IsValid())
	{
		return false;
	}

	const TSharedRef<const FMarkingMenuViewState> ViewState = Session->GetViewState();
	if (ViewState->SlotBoxSizes[static_cast<int32>(EMarkingMenuSlot::S)].IsZero())
	{
		AddWarning(TEXT("Requires a Slate renderer"));
		return true;
	}

	const FVector2f Origin(100.0f, 100.0f);
	const FVector2f SCenter = GetSessionTestBoxCenter(*ViewState, EMarkingMenuSlot::S);
	Session->UpdateCursor(Origin + SCenter, 0.05);
	Session->UpdateCursor(Origin + FVector2f(0.0f, UE::MarkingMenus::GetOverflowRowCenter(0).Y), 0.08);
	TestTrue(TEXT("Dragging through S did not open the submenu"), ViewState->OriginScreen == Origin);

	const FMarkingMenuItem* Item = Session->GetSelectableItem();
	if (TestNotNull(TEXT("The Overflow row is selectable"), Item))
	{
		TestEqual(TEXT("Entry"), Item->EntryName, FName("Row"));
	}

	// The row under the cursor wins, even once the cursor has rested for longer than the hold delay.
	Session->Tick(0.5);
	TestTrue(TEXT("Resting on the row does not open the submenu behind it"), ViewState->OriginScreen == Origin);
	const FMarkingMenuItem* RestingItem = Session->GetSelectableItem();
	if (TestNotNull(TEXT("The Overflow row is still selectable"), RestingItem))
	{
		TestEqual(TEXT("Entry after resting"), RestingItem->EntryName, FName("Row"));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSessionSubMenuAtSWithoutOverflowOpensAtOnceTest, "Editor.MarkingMenus.Session.SubMenuAtSWithoutOverflowOpensAtOnce", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSessionSubMenuAtSWithoutOverflowOpensAtOnceTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Session;
	const FScopedTestMenu Menu("MarkingMenusTest.Session.SubMenuAtSWithoutOverflowOpensAtOnce", [](UToolMenu& InMenu)
	{
		InMenu.AddSection("S").AddSubMenu(
			"More",
			FText::FromString(TEXT("More")),
			FText::GetEmpty(),
			FNewToolMenuChoice(FNewToolMenuDelegate::CreateLambda([](UToolMenu* InSubMenu)
			{
				if (InSubMenu != nullptr)
				{
					InSubMenu->AddSection("E").AddMenuEntry("Inner", FText::FromString(TEXT("Inner")), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([]() {})));
				}
			})));
	});
	const TUniquePtr<FMarkingMenuSession> Session = MakeSessionTestSessionWithSettings(*this, Menu, 1.0f, FMarkingMenuInputSettings(), true);
	if (!Session.IsValid())
	{
		return false;
	}

	const TSharedRef<const FMarkingMenuViewState> ViewState = Session->GetViewState();
	if (ViewState->SlotBoxSizes[static_cast<int32>(EMarkingMenuSlot::S)].IsZero())
	{
		AddWarning(TEXT("Requires a Slate renderer"));
		return true;
	}

	// Nothing lies past S, so there is nothing to wait for.
	const FVector2f Origin(100.0f, 100.0f);
	const FVector2f SCenter = GetSessionTestBoxCenter(*ViewState, EMarkingMenuSlot::S);
	Session->UpdateCursor(Origin + SCenter, 0.05);
	TestTrue(TEXT("Without Overflow the S submenu opens at the cursor at once"), ViewState->OriginScreen == Origin + SCenter);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
