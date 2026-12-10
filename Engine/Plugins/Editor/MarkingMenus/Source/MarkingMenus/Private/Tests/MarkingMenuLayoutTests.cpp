// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Framework/Commands/UICommandList.h"
#include "IMarkingMenusModule.h"
#include "Internationalization/Text.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenuLayout.h"
#include "MarkingMenuTypes.h"
#include "Misc/Attribute.h"
#include "Misc/Optional.h"
#include "Misc/ScopeExit.h"
#include "Templates/SharedPointer.h"
#include "Tests/MarkingMenuTestUtils.h"
#include "Textures/SlateIcon.h"
#include "ToolMenu.h"
#include "ToolMenuContext.h"
#include "ToolMenuDelegates.h"
#include "ToolMenuEntry.h"
#include "ToolMenuSection.h"
#include "UObject/NameTypes.h"

namespace UE::MarkingMenus::Tests::LayoutTestHelpers
{
	/** Adds a menu entry labeled with its name whose action increments InOutCount. */
	static FToolMenuEntry& AddCountingEntry(FToolMenuSection& InSection, FName InName, int32& InOutCount)
	{
		return InSection.AddMenuEntry(InName, FText::FromName(InName), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([&InOutCount]() { ++InOutCount; })));
	}

	static FName MakeIndexedEntryName(int32 InIndex)
	{
		return FName(*FString::Printf(TEXT("E%d"), InIndex));
	}

	/** EntryName in InSlot, or NAME_None when the slot is empty. */
	static FName GetSlotEntryName(const FMarkingMenuLayout& InLayout, EMarkingMenuSlot InSlot)
	{
		const FMarkingMenuItem* Item = InLayout.GetSlotItem(InSlot);
		return Item != nullptr ? Item->EntryName : FName(NAME_None);
	}

	/** Overflow entry names in order, comma separated. */
	static FString JoinOverflowNames(const FMarkingMenuLayout& InLayout)
	{
		FString Result;
		for (const FMarkingMenuItem& Item : InLayout.Overflow)
		{
			if (!Result.IsEmpty())
			{
				Result += TEXT(",");
			}
			Result += Item.EntryName.ToString();
		}
		return Result;
	}

	/** Unset, with a test error, when the menu fails to generate. */
	static TOptional<FMarkingMenuLayout> GenerateAndResolve(FAutomationTestBase& InTest, const FScopedTestMenu& InMenu, const FToolMenuContext& InContext)
	{
		UToolMenu* GeneratedMenu = InMenu.Generate(InContext);
		if (GeneratedMenu == nullptr)
		{
			InTest.AddError(TEXT("GenerateMenu returned null."));
			return TOptional<FMarkingMenuLayout>();
		}
		return UE::MarkingMenus::ResolveLayout(*GeneratedMenu);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuLayoutDirectionSectionsTest, "Editor.MarkingMenus.Layout.DirectionSections", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuLayoutDirectionSectionsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::LayoutTestHelpers;
	int32 Count = 0;
	const FScopedTestMenu Menu("MarkingMenusTest.Layout.DirectionSections", [&Count](UToolMenu& InMenu)
	{
		AddCountingEntry(InMenu.AddSection("N"), "Up", Count);
		AddCountingEntry(InMenu.AddSection("E"), "Right", Count);
	});

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolve(*this, Menu, FToolMenuContext());
	if (!Layout.IsSet())
	{
		return false;
	}

	TestEqual(TEXT("N"), GetSlotEntryName(*Layout, EMarkingMenuSlot::N), FName("Up"));
	TestEqual(TEXT("E"), GetSlotEntryName(*Layout, EMarkingMenuSlot::E), FName("Right"));
	static constexpr EMarkingMenuSlot EmptySlots[] =
	{
		EMarkingMenuSlot::NE, EMarkingMenuSlot::SE, EMarkingMenuSlot::S, EMarkingMenuSlot::SW, EMarkingMenuSlot::W, EMarkingMenuSlot::NW
	};
	for (const EMarkingMenuSlot EmptySlot : EmptySlots)
	{
		TestNull(*FString::Printf(TEXT("%ls is empty"), LexToString(EmptySlot)), Layout->GetSlotItem(EmptySlot));
	}
	TestEqual(TEXT("Overflow count"), Layout->Overflow.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuLayoutSameDirectionOverflowTest, "Editor.MarkingMenus.Layout.SameDirectionOverflow", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuLayoutSameDirectionOverflowTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::LayoutTestHelpers;
	int32 Count = 0;
	const FScopedTestMenu Menu("MarkingMenusTest.Layout.SameDirectionOverflow", [&Count](UToolMenu& InMenu)
	{
		FToolMenuSection& Section = InMenu.AddSection("N");
		AddCountingEntry(Section, "A", Count);
		AddCountingEntry(Section, "B", Count);
	});

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolve(*this, Menu, FToolMenuContext());
	if (!Layout.IsSet())
	{
		return false;
	}

	TestEqual(TEXT("N"), GetSlotEntryName(*Layout, EMarkingMenuSlot::N), FName("A"));
	TestEqual(TEXT("Overflow"), JoinOverflowNames(*Layout), FString(TEXT("B")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuLayoutOtherSectionsOverflowTest, "Editor.MarkingMenus.Layout.OtherSectionsOverflow", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuLayoutOtherSectionsOverflowTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::LayoutTestHelpers;
	int32 Count = 0;
	const FScopedTestMenu Menu("MarkingMenusTest.Layout.OtherSectionsOverflow", [&Count](UToolMenu& InMenu)
	{
		AddCountingEntry(InMenu.AddSection("N"), "A", Count);
		AddCountingEntry(InMenu.AddSection("Misc"), "M", Count);
		AddCountingEntry(InMenu.AddSection("Overflow"), "O", Count);
	});

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolve(*this, Menu, FToolMenuContext());
	if (!Layout.IsSet())
	{
		return false;
	}

	TestEqual(TEXT("N"), GetSlotEntryName(*Layout, EMarkingMenuSlot::N), FName("A"));
	TestEqual(TEXT("Overflow in section order"), JoinOverflowNames(*Layout), FString(TEXT("M,O")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuLayoutAutoLayoutTest, "Editor.MarkingMenus.Layout.AutoLayout", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuLayoutAutoLayoutTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::LayoutTestHelpers;
	int32 Count = 0;
	const FScopedTestMenu Menu("MarkingMenusTest.Layout.AutoLayout", [&Count](UToolMenu& InMenu)
	{
		FToolMenuSection& Section = InMenu.AddSection("Main");
		for (int32 Index = 0; Index < 10; ++Index)
		{
			AddCountingEntry(Section, MakeIndexedEntryName(Index), Count);
		}
	});

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolve(*this, Menu, FToolMenuContext());
	if (!Layout.IsSet())
	{
		return false;
	}

	static constexpr EMarkingMenuSlot ExpectedOrder[MarkingMenuRadialSlotCount] =
	{
		EMarkingMenuSlot::N, EMarkingMenuSlot::E, EMarkingMenuSlot::S, EMarkingMenuSlot::W,
		EMarkingMenuSlot::NE, EMarkingMenuSlot::SE, EMarkingMenuSlot::SW, EMarkingMenuSlot::NW
	};
	for (int32 Index = 0; Index < MarkingMenuRadialSlotCount; ++Index)
	{
		TestEqual(*FString::Printf(TEXT("Slot %ls"), LexToString(ExpectedOrder[Index])), GetSlotEntryName(*Layout, ExpectedOrder[Index]), MakeIndexedEntryName(Index));
	}
	TestEqual(TEXT("Overflow"), JoinOverflowNames(*Layout), FString(TEXT("E8,E9")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuLayoutAutoLayoutOverflowSectionTest, "Editor.MarkingMenus.Layout.AutoLayoutOverflowSection", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuLayoutAutoLayoutOverflowSectionTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::LayoutTestHelpers;
	int32 Count = 0;
	const FScopedTestMenu Menu("MarkingMenusTest.Layout.AutoLayoutOverflowSection", [&Count](UToolMenu& InMenu)
	{
		AddCountingEntry(InMenu.AddSection("Main"), "A", Count);
		AddCountingEntry(InMenu.AddSection("Overflow"), "O", Count);
	});

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolve(*this, Menu, FToolMenuContext());
	if (!Layout.IsSet())
	{
		return false;
	}

	TestEqual(TEXT("N"), GetSlotEntryName(*Layout, EMarkingMenuSlot::N), FName("A"));
	static constexpr EMarkingMenuSlot EmptySlots[] =
	{
		EMarkingMenuSlot::E, EMarkingMenuSlot::S, EMarkingMenuSlot::W, EMarkingMenuSlot::NE, EMarkingMenuSlot::SE, EMarkingMenuSlot::SW, EMarkingMenuSlot::NW
	};
	for (const EMarkingMenuSlot EmptySlot : EmptySlots)
	{
		TestNull(*FString::Printf(TEXT("%ls is empty"), LexToString(EmptySlot)), Layout->GetSlotItem(EmptySlot));
	}
	TestEqual(TEXT("Overflow"), JoinOverflowNames(*Layout), FString(TEXT("O")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuLayoutSkipsIneligibleEntriesTest, "Editor.MarkingMenus.Layout.SkipsIneligibleEntries", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuLayoutSkipsIneligibleEntriesTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::LayoutTestHelpers;
	int32 Count = 0;
	const FScopedTestMenu Menu("MarkingMenusTest.Layout.SkipsIneligibleEntries", [&Count](UToolMenu& InMenu)
	{
		// Names are distinct because a section replaces same-named entries. The hidden entry has a bound action so that
		// only the rule under test can exclude it.
		FToolMenuSection& Section = InMenu.AddSection("N");
		Section.AddSeparator("Separator");
		AddCountingEntry(Section, "Hidden", Count).Visibility = TAttribute<bool>(false);
		Section.AddMenuEntry("Unbound", FText::FromName("Unbound"), FText::GetEmpty(), FSlateIcon(), FUIAction());
		AddCountingEntry(Section, "Real", Count);
	});

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolve(*this, Menu, FToolMenuContext());
	if (!Layout.IsSet())
	{
		return false;
	}

	TestEqual(TEXT("N"), GetSlotEntryName(*Layout, EMarkingMenuSlot::N), FName("Real"));
	TestEqual(TEXT("Overflow count"), Layout->Overflow.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuLayoutSubMenuEntryTakesSlotTest, "Editor.MarkingMenus.Layout.SubMenuEntryTakesSlot", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuLayoutSubMenuEntryTakesSlotTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::LayoutTestHelpers;
	int32 Count = 0;
	const FScopedTestMenu Menu("MarkingMenusTest.Layout.SubMenuEntryTakesSlot", [&Count](UToolMenu& InMenu)
	{
		InMenu.AddSection("N").AddSubMenu(
			"More",
			FText::FromName("More"),
			FText::GetEmpty(),
			FNewToolMenuChoice(FNewToolMenuDelegate::CreateLambda([](UToolMenu*) {})));
		AddCountingEntry(InMenu.AddSection("E"), "Real", Count);
	});

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolve(*this, Menu, FToolMenuContext());
	if (!Layout.IsSet())
	{
		return false;
	}

	const FMarkingMenuItem* NorthItem = Layout->GetSlotItem(EMarkingMenuSlot::N);
	TestNotNull(TEXT("N holds the submenu"), NorthItem);
	if (NorthItem == nullptr)
	{
		return false;
	}
	TestEqual(TEXT("N entry name"), NorthItem->EntryName, FName("More"));
	TestTrue(TEXT("N is a submenu item"), NorthItem->bIsSubMenu);
	TestTrue(TEXT("N is enabled"), NorthItem->IsEnabled());

	const FMarkingMenuItem* EastItem = Layout->GetSlotItem(EMarkingMenuSlot::E);
	TestNotNull(TEXT("E holds Real"), EastItem);
	if (EastItem == nullptr)
	{
		return false;
	}
	TestEqual(TEXT("E entry name"), EastItem->EntryName, FName("Real"));
	TestFalse(TEXT("E is not a submenu item"), EastItem->bIsSubMenu);
	TestEqual(TEXT("Overflow count"), Layout->Overflow.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuLayoutSubMenuEntryKeepsItsCanExecuteTest, "Editor.MarkingMenus.Layout.SubMenuEntryKeepsItsCanExecute", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuLayoutSubMenuEntryKeepsItsCanExecuteTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::LayoutTestHelpers;
	const FScopedTestMenu Menu("MarkingMenusTest.Layout.SubMenuEntryKeepsItsCanExecute", [](UToolMenu& InMenu)
	{
		const FNewToolMenuChoice EmptySubMenu(FNewToolMenuDelegate::CreateLambda([](UToolMenu*) {}));
		const FToolUIActionChoice DisabledAction(FUIAction(FExecuteAction(), FCanExecuteAction::CreateLambda([]() { return false; })));
		const FToolUIActionChoice EnabledAction(FUIAction(FExecuteAction(), FCanExecuteAction::CreateLambda([]() { return true; })));
		InMenu.AddSection("N").AddSubMenu("Off", FText::FromName("Off"), FText::GetEmpty(), EmptySubMenu, DisabledAction, EUserInterfaceActionType::Button);
		InMenu.AddSection("E").AddSubMenu("On", FText::FromName("On"), FText::GetEmpty(), EmptySubMenu, EnabledAction, EUserInterfaceActionType::Button);
		InMenu.AddSection("S").AddSubMenu("Plain", FText::FromName("Plain"), FText::GetEmpty(), EmptySubMenu);
	});

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolve(*this, Menu, FToolMenuContext());
	if (!Layout.IsSet())
	{
		return false;
	}

	const FMarkingMenuItem* OffItem = Layout->GetSlotItem(EMarkingMenuSlot::N);
	const FMarkingMenuItem* OnItem = Layout->GetSlotItem(EMarkingMenuSlot::E);
	const FMarkingMenuItem* PlainItem = Layout->GetSlotItem(EMarkingMenuSlot::S);
	if (OffItem == nullptr || OnItem == nullptr || PlainItem == nullptr)
	{
		AddError(TEXT("N, E and S should each hold a submenu item."));
		return false;
	}

	TestTrue(TEXT("N is a submenu item"), OffItem->bIsSubMenu);
	TestTrue(TEXT("E is a submenu item"), OnItem->bIsSubMenu);
	TestTrue(TEXT("S is a submenu item"), PlainItem->bIsSubMenu);
	TestFalse(TEXT("N follows its CanExecute and is disabled"), OffItem->IsEnabled());
	TestTrue(TEXT("E follows its CanExecute and is enabled"), OnItem->IsEnabled());
	TestTrue(TEXT("S has no action and is enabled"), PlainItem->IsEnabled());
	TestFalse(TEXT("N never binds ExecuteAction"), OffItem->Action.ExecuteAction.IsBound());
	TestFalse(TEXT("E never binds ExecuteAction"), OnItem->Action.ExecuteAction.IsBound());
	TestFalse(TEXT("S never binds ExecuteAction"), PlainItem->Action.ExecuteAction.IsBound());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuLayoutSubMenuTargetSetsSubMenuNameTest, "Editor.MarkingMenus.Layout.SubMenuTargetSetsSubMenuName", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuLayoutSubMenuTargetSetsSubMenuNameTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::LayoutTestHelpers;
	const FName MenuName("MarkingMenusTest.Layout.SubMenuTargetSetsSubMenuName");
	const FName TargetMenuName("Target.Menu");
	const FName TestOwner("MarkingMenusTest.Layout.SubMenuTargets");
	int32 Count = 0;
	const FScopedTestMenu Menu(MenuName, [&Count](UToolMenu& InMenu)
	{
		InMenu.AddSection("N").AddSubMenu("Open", FText::FromName("Open"), FText::GetEmpty(), FNewToolMenuChoice(FNewToolMenuDelegate()));
		InMenu.AddSection("E").AddSubMenu("Plain", FText::FromName("Plain"), FText::GetEmpty(), FNewToolMenuChoice(FNewToolMenuDelegate()));
		AddCountingEntry(InMenu.AddSection("S"), "Run", Count);
	});

	IMarkingMenusModule& Module = IMarkingMenusModule::Get();
	ON_SCOPE_EXIT
	{
		Module.UnregisterOwner(TestOwner);
	};
	Module.RegisterSubMenuTarget(MenuName, "Open", TargetMenuName, TestOwner);
	// A target on a plain command entry must not turn it into a submenu.
	Module.RegisterSubMenuTarget(MenuName, "Run", TargetMenuName, TestOwner);

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolve(*this, Menu, FToolMenuContext());
	if (!Layout.IsSet())
	{
		return false;
	}

	const FMarkingMenuItem* NorthItem = Layout->GetSlotItem(EMarkingMenuSlot::N);
	TestNotNull(TEXT("N holds Open"), NorthItem);
	if (NorthItem == nullptr)
	{
		return false;
	}
	TestTrue(TEXT("N is a submenu item"), NorthItem->bIsSubMenu);
	TestEqual(TEXT("N opens the target menu"), NorthItem->SubMenuName, TargetMenuName);

	const FMarkingMenuItem* EastItem = Layout->GetSlotItem(EMarkingMenuSlot::E);
	TestNotNull(TEXT("E holds Plain"), EastItem);
	if (EastItem == nullptr)
	{
		return false;
	}
	TestTrue(TEXT("E is a submenu item"), EastItem->bIsSubMenu);
	TestEqual(TEXT("E has no target"), EastItem->SubMenuName, FName(NAME_None));

	const FMarkingMenuItem* SouthItem = Layout->GetSlotItem(EMarkingMenuSlot::S);
	TestNotNull(TEXT("S holds Run"), SouthItem);
	if (SouthItem == nullptr)
	{
		return false;
	}
	TestFalse(TEXT("S is not a submenu item"), SouthItem->bIsSubMenu);
	TestEqual(TEXT("S has no submenu name"), SouthItem->SubMenuName, FName(NAME_None));
	TestTrue(TEXT("S action is bound"), SouthItem->Action.ExecuteAction.IsBound());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuLayoutDisabledEntryKeepsSlotTest, "Editor.MarkingMenus.Layout.DisabledEntryKeepsSlot", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuLayoutDisabledEntryKeepsSlotTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::LayoutTestHelpers;
	int32 Count = 0;
	const FScopedTestMenu Menu("MarkingMenusTest.Layout.DisabledEntryKeepsSlot", [&Count](UToolMenu& InMenu)
	{
		InMenu.AddSection("N").AddMenuEntry(
			"D",
			FText::FromName("D"),
			FText::GetEmpty(),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([&Count]() { ++Count; }), FCanExecuteAction::CreateLambda([]() { return false; })));
	});

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolve(*this, Menu, FToolMenuContext());
	if (!Layout.IsSet())
	{
		return false;
	}

	const FMarkingMenuItem* Item = Layout->GetSlotItem(EMarkingMenuSlot::N);
	if (Item == nullptr)
	{
		AddError(TEXT("N is empty."));
		return false;
	}
	TestEqual(TEXT("N"), Item->EntryName, FName("D"));
	TestFalse(TEXT("D is disabled"), Item->IsEnabled());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuLayoutCheckedStateFollowsActionTest, "Editor.MarkingMenus.Layout.CheckedStateFollowsAction", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuLayoutCheckedStateFollowsActionTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::LayoutTestHelpers;
	bool bChecked = false;
	const FScopedTestMenu Menu("MarkingMenusTest.Layout.CheckedStateFollowsAction", [&bChecked](UToolMenu& InMenu)
	{
		InMenu.AddSection("N").AddMenuEntry(
			"Toggle",
			FText::FromName("Toggle"),
			FText::GetEmpty(),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([]() {}), FCanExecuteAction(), FIsActionChecked::CreateLambda([&bChecked]() { return bChecked; })));
	});

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolve(*this, Menu, FToolMenuContext());
	if (!Layout.IsSet())
	{
		return false;
	}

	const FMarkingMenuItem* Item = Layout->GetSlotItem(EMarkingMenuSlot::N);
	TestNotNull(TEXT("N holds Toggle"), Item);
	if (Item == nullptr)
	{
		return false;
	}
	TestFalse(TEXT("Unchecked while the action reports unchecked"), Item->IsChecked());
	bChecked = true;
	TestTrue(TEXT("Checked state is read live"), Item->IsChecked());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuLayoutDuplicateNamesOverflowTest, "Editor.MarkingMenus.Layout.DuplicateNamesOverflow", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuLayoutDuplicateNamesOverflowTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::LayoutTestHelpers;
	AddExpectedMessage(TEXT("Marking menu 'MarkingMenusTest.Layout.DuplicateNamesOverflow' has more than one entry named 'X'"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);

	int32 Count = 0;
	const FScopedTestMenu Menu("MarkingMenusTest.Layout.DuplicateNamesOverflow", [&Count](UToolMenu& InMenu)
	{
		AddCountingEntry(InMenu.AddSection("N"), "X", Count);
		AddCountingEntry(InMenu.AddSection("E"), "X", Count);
	});

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolve(*this, Menu, FToolMenuContext());
	if (!Layout.IsSet())
	{
		return false;
	}

	TestEqual(TEXT("N"), GetSlotEntryName(*Layout, EMarkingMenuSlot::N), FName("X"));
	TestNull(TEXT("E is empty"), Layout->GetSlotItem(EMarkingMenuSlot::E));
	TestEqual(TEXT("Overflow"), JoinOverflowNames(*Layout), FString(TEXT("X")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuLayoutCommandEntryResolvesThroughContextTest, "Editor.MarkingMenus.Layout.CommandEntryResolvesThroughContext", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuLayoutCommandEntryResolvesThroughContextTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::LayoutTestHelpers;
	FScopedTestCommands Commands;
	const TSharedPtr<FUICommandInfo> EntryCommand = FMarkingMenuTestCommands::Get().EntryCommand;
	if (!EntryCommand.IsValid())
	{
		AddError(TEXT("EntryCommand is not registered."));
		return false;
	}

	const FScopedTestMenu Menu("MarkingMenusTest.Layout.CommandEntryResolvesThroughContext", [&EntryCommand](UToolMenu& InMenu)
	{
		InMenu.AddSection("N").AddMenuEntry(EntryCommand);
	});

	int32 Count = 0;
	const TSharedRef<FUICommandList> CommandList = MakeShared<FUICommandList>();
	CommandList->MapAction(EntryCommand, FExecuteAction::CreateLambda([&Count]() { ++Count; }));
	FToolMenuContext Context;
	Context.AppendCommandList(CommandList);

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolve(*this, Menu, Context);
	if (!Layout.IsSet())
	{
		return false;
	}

	const FMarkingMenuItem* Item = Layout->GetSlotItem(EMarkingMenuSlot::N);
	if (Item == nullptr)
	{
		AddError(TEXT("N is empty."));
		return false;
	}
	TestEqual(TEXT("N entry name"), Item->EntryName, FName("EntryCommand"));
	TestEqual(TEXT("N label"), Item->Label, EntryCommand->GetLabel());
	Item->Action.Execute();
	TestEqual(TEXT("Executing N runs the mapped action"), Count, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuLayoutUnmappedCommandSkippedTest, "Editor.MarkingMenus.Layout.UnmappedCommandSkipped", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuLayoutUnmappedCommandSkippedTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::LayoutTestHelpers;
	FScopedTestCommands Commands;
	const TSharedPtr<FUICommandInfo> EntryCommand = FMarkingMenuTestCommands::Get().EntryCommand;
	if (!EntryCommand.IsValid())
	{
		AddError(TEXT("EntryCommand is not registered."));
		return false;
	}

	const FScopedTestMenu Menu("MarkingMenusTest.Layout.UnmappedCommandSkipped", [&EntryCommand](UToolMenu& InMenu)
	{
		InMenu.AddSection("N").AddMenuEntry(EntryCommand);
	});

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolve(*this, Menu, FToolMenuContext());
	if (!Layout.IsSet())
	{
		return false;
	}

	TestNull(TEXT("N is empty"), Layout->GetSlotItem(EMarkingMenuSlot::N));
	TestEqual(TEXT("Overflow count"), Layout->Overflow.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuLayoutEmptyMenuTest, "Editor.MarkingMenus.Layout.EmptyMenu", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuLayoutEmptyMenuTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::LayoutTestHelpers;
	const FScopedTestMenu Menu("MarkingMenusTest.Layout.EmptyMenu", [](UToolMenu& InMenu)
	{
		InMenu.AddSection("Main").AddSeparator("Separator");
	});

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolve(*this, Menu, FToolMenuContext());
	if (!Layout.IsSet())
	{
		return false;
	}

	TestTrue(TEXT("Layout is empty"), Layout->IsEmpty());
	return true;
}

namespace UE::MarkingMenus::Tests::LayoutTestHelpers
{
	/** A Marking Menu user entry in InSlot that opens InSubMenu. */
	static FMarkingMenuUserEntry LayoutTest_MakeMenuEntry(FName InName, EMarkingMenuSlot InSlot, FName InSubMenu)
	{
		FMarkingMenuUserEntry Entry;
		Entry.Name = InName;
		Entry.Slot = InSlot;
		Entry.ActionType = EMarkingMenuUserActionType::Menu;
		Entry.SubMenu = InSubMenu;
		return Entry;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuLayoutCustomMenuOpensWithUserEntriesOnlyTest, "Editor.MarkingMenus.Layout.CustomMenuOpensWithUserEntriesOnly", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuLayoutCustomMenuOpensWithUserEntriesOnlyTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::LayoutTestHelpers;
	const FScopedTestMenu Menu("MarkingMenusTest.Layout.CustomMenuOpensWithUserEntriesOnly", [](UToolMenu& InMenu)
	{
		InMenu.AddSection("Main").AddSeparator("Separator");
	});
	const UToolMenu* GeneratedMenu = Menu.Generate(FToolMenuContext());
	if (GeneratedMenu == nullptr)
	{
		AddError(TEXT("GenerateMenu returned null."));
		return false;
	}

	FMarkingMenuUserEntry Entry;
	Entry.Name = "Mine";
	Entry.Slot = EMarkingMenuSlot::N;
	Entry.ActionType = EMarkingMenuUserActionType::Python;
	Entry.Script = TEXT("print(1)");
	FMarkingMenuCustomization Customization;
	Customization.UserEntries.Add(Entry);

	TestTrue(TEXT("Not custom: the layout stays empty"), UE::MarkingMenus::ResolveLayout(*GeneratedMenu, &Customization, false).IsEmpty());

	const FMarkingMenuLayout CustomLayout = UE::MarkingMenus::ResolveLayout(*GeneratedMenu, &Customization, true);
	const FMarkingMenuItem* Item = CustomLayout.GetSlotItem(EMarkingMenuSlot::N);
	TestNotNull(TEXT("Custom: N holds the entry"), Item);
	if (Item == nullptr)
	{
		return false;
	}
	TestEqual(TEXT("Entry name"), Item->EntryName, FName("Mine"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuLayoutMenuEntryItemTest, "Editor.MarkingMenus.Layout.MenuEntryItem", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuLayoutMenuEntryItemTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::LayoutTestHelpers;
	const FName TargetMenuName("MarkingMenusTest.Layout.MenuEntryItem.Target");
	const FName MissingMenuName("MarkingMenusTest.NoSuchMenu");

	TArray<FMarkingMenuTrigger> Triggers;
	Triggers.Add(MakeTestMenuTrigger("MarkingMenusTest.Layout.MenuEntryItem.Trigger", TargetMenuName, FText::FromString(TEXT("Target"))));
	const FScopedTestTriggers ScopedTriggers(Triggers);

	const FScopedTestMenu Menu("MarkingMenusTest.Layout.MenuEntryItem", [](UToolMenu& InMenu)
	{
		InMenu.AddSection("Main").AddSeparator("Separator");
	});
	const UToolMenu* GeneratedMenu = Menu.Generate(FToolMenuContext());
	if (GeneratedMenu == nullptr)
	{
		AddError(TEXT("GenerateMenu returned null."));
		return false;
	}

	FMarkingMenuCustomization Customization;
	Customization.UserEntries.Add(LayoutTest_MakeMenuEntry("Open", EMarkingMenuSlot::E, TargetMenuName));
	{
		const FMarkingMenuLayout Layout = UE::MarkingMenus::ResolveLayout(*GeneratedMenu, &Customization, true);
		const FMarkingMenuItem* Item = Layout.GetSlotItem(EMarkingMenuSlot::E);
		TestNotNull(TEXT("E holds the Marking Menu entry"), Item);
		if (Item == nullptr)
		{
			return false;
		}
		TestTrue(TEXT("Is a submenu item"), Item->bIsSubMenu);
		TestEqual(TEXT("Opens the target menu"), Item->SubMenuName, TargetMenuName);
		TestEqual(TEXT("Label is the target trigger's display name"), Item->Label.ToString(), FString(TEXT("Target")));
		TestTrue(TEXT("Enabled"), Item->IsEnabled());
	}

	Customization.UserEntries[0].Label = FText::FromString(TEXT("Mine"));
	{
		const FMarkingMenuLayout Layout = UE::MarkingMenus::ResolveLayout(*GeneratedMenu, &Customization, true);
		const FMarkingMenuItem* Item = Layout.GetSlotItem(EMarkingMenuSlot::E);
		TestNotNull(TEXT("E holds the labeled entry"), Item);
		if (Item == nullptr)
		{
			return false;
		}
		TestEqual(TEXT("The entry's own label wins"), Item->Label.ToString(), FString(TEXT("Mine")));
	}

	Customization.UserEntries[0].SubMenu = MissingMenuName;
	{
		const FMarkingMenuLayout Layout = UE::MarkingMenus::ResolveLayout(*GeneratedMenu, &Customization, true);
		const FMarkingMenuItem* Item = Layout.GetSlotItem(EMarkingMenuSlot::E);
		TestNotNull(TEXT("E holds the entry without a target"), Item);
		if (Item == nullptr)
		{
			return false;
		}
		TestFalse(TEXT("Disabled without a target"), Item->IsEnabled());
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
