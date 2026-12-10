// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Framework/Commands/UICommandList.h"
#include "Internationalization/Text.h"
#include "Layout/MarkingMenuUserEntries.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenuLayout.h"
#include "MarkingMenuTypes.h"
#include "Misc/Optional.h"
#include "Modules/ModuleManager.h"
#include "Templates/SharedPointer.h"
#include "Tests/MarkingMenuTestUtils.h"
#include "Textures/SlateIcon.h"
#include "ToolMenu.h"
#include "ToolMenuContext.h"
#include "ToolMenuEntry.h"
#include "ToolMenuSection.h"
#include "UObject/NameTypes.h"

namespace UE::MarkingMenus::Tests::CustomizationTestHelpers
{
	static void AddNoOpEntry(FToolMenuSection& InSection, FName InName)
	{
		InSection.AddMenuEntry(InName, FText::FromName(InName), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([]() {})));
	}

	/** Direction layout with N "A" and E "B". */
	static void PopulateDirectionMenu(UToolMenu& InMenu)
	{
		AddNoOpEntry(InMenu.AddSection("N"), "A");
		AddNoOpEntry(InMenu.AddSection("E"), "B");
	}

	static FMarkingMenuEntryOverride MakeOverride(FName InEntryName, EMarkingMenuSlot InSlot, bool bInHidden = false)
	{
		FMarkingMenuEntryOverride Result;
		Result.EntryName = InEntryName;
		Result.Slot = InSlot;
		Result.bHidden = bInHidden;
		return Result;
	}

	static FMarkingMenuUserEntry MakeScriptEntry(FName InName, EMarkingMenuSlot InSlot, EMarkingMenuUserActionType InActionType, const FString& InScript)
	{
		FMarkingMenuUserEntry Result;
		Result.Name = InName;
		Result.Slot = InSlot;
		Result.ActionType = InActionType;
		Result.Script = InScript;
		return Result;
	}

	static FMarkingMenuUserEntry MakeCommandEntry(FName InName, EMarkingMenuSlot InSlot, FName InCommand)
	{
		FMarkingMenuUserEntry Result;
		Result.Name = InName;
		Result.Slot = InSlot;
		Result.ActionType = EMarkingMenuUserActionType::EditorCommand;
		Result.Command = InCommand;
		return Result;
	}

	static FName GetSlotEntryName(const FMarkingMenuLayout& InLayout, EMarkingMenuSlot InSlot)
	{
		const FMarkingMenuItem* Item = InLayout.GetSlotItem(InSlot);
		return Item != nullptr ? Item->EntryName : FName(NAME_None);
	}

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
	static TOptional<FMarkingMenuLayout> GenerateAndResolveCustomized(FAutomationTestBase& InTest, const FScopedTestMenu& InMenu, const FToolMenuContext& InContext, const FMarkingMenuCustomization* InCustomization)
	{
		UToolMenu* GeneratedMenu = InMenu.Generate(InContext);
		if (GeneratedMenu == nullptr)
		{
			InTest.AddError(TEXT("GenerateMenu returned null."));
			return TOptional<FMarkingMenuLayout>();
		}
		return UE::MarkingMenus::ResolveLayout(*GeneratedMenu, InCustomization);
	}

	static bool IsPythonAvailable()
	{
		return FModuleManager::Get().IsModuleLoaded("PythonScriptPlugin");
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuCustomizationOverrideMovesEntryTest, "Editor.MarkingMenus.Customization.OverrideMovesEntry", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuCustomizationOverrideMovesEntryTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::CustomizationTestHelpers;
	const FScopedTestMenu Menu("MarkingMenusTest.Customization.OverrideMovesEntry", [](UToolMenu& InMenu) { PopulateDirectionMenu(InMenu); });

	FMarkingMenuCustomization Customization;
	Customization.Overrides.Add(MakeOverride("A", EMarkingMenuSlot::S));

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolveCustomized(*this, Menu, FToolMenuContext(), &Customization);
	if (!Layout.IsSet())
	{
		return false;
	}

	TestEqual(TEXT("S"), GetSlotEntryName(*Layout, EMarkingMenuSlot::S), FName("A"));
	TestEqual(TEXT("N"), GetSlotEntryName(*Layout, EMarkingMenuSlot::N), FName(NAME_None));
	TestEqual(TEXT("E"), GetSlotEntryName(*Layout, EMarkingMenuSlot::E), FName("B"));
	TestEqual(TEXT("Overflow"), JoinOverflowNames(*Layout), FString());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuCustomizationOverrideHidesEntryTest, "Editor.MarkingMenus.Customization.OverrideHidesEntry", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuCustomizationOverrideHidesEntryTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::CustomizationTestHelpers;
	const FScopedTestMenu Menu("MarkingMenusTest.Customization.OverrideHidesEntry", [](UToolMenu& InMenu) { PopulateDirectionMenu(InMenu); });

	FMarkingMenuCustomization HideA;
	HideA.Overrides.Add(MakeOverride("A", EMarkingMenuSlot::Overflow, true));
	const TOptional<FMarkingMenuLayout> HiddenA = GenerateAndResolveCustomized(*this, Menu, FToolMenuContext(), &HideA);
	if (!HiddenA.IsSet())
	{
		return false;
	}
	TestEqual(TEXT("N is empty"), GetSlotEntryName(*HiddenA, EMarkingMenuSlot::N), FName(NAME_None));
	TestEqual(TEXT("E"), GetSlotEntryName(*HiddenA, EMarkingMenuSlot::E), FName("B"));
	TestEqual(TEXT("A is not in Overflow"), JoinOverflowNames(*HiddenA), FString());

	FMarkingMenuCustomization HideBoth;
	HideBoth.Overrides.Add(MakeOverride("A", EMarkingMenuSlot::Overflow, true));
	HideBoth.Overrides.Add(MakeOverride("B", EMarkingMenuSlot::Overflow, true));
	const TOptional<FMarkingMenuLayout> HiddenBoth = GenerateAndResolveCustomized(*this, Menu, FToolMenuContext(), &HideBoth);
	if (!HiddenBoth.IsSet())
	{
		return false;
	}
	TestTrue(TEXT("Hiding every entry leaves an empty layout"), HiddenBoth->IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuCustomizationOverrideToOverflowTest, "Editor.MarkingMenus.Customization.OverrideToOverflow", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuCustomizationOverrideToOverflowTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::CustomizationTestHelpers;
	const FScopedTestMenu Menu("MarkingMenusTest.Customization.OverrideToOverflow", [](UToolMenu& InMenu) { PopulateDirectionMenu(InMenu); });

	FMarkingMenuCustomization Customization;
	Customization.Overrides.Add(MakeOverride("A", EMarkingMenuSlot::Overflow));

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolveCustomized(*this, Menu, FToolMenuContext(), &Customization);
	if (!Layout.IsSet())
	{
		return false;
	}

	TestEqual(TEXT("Overflow"), JoinOverflowNames(*Layout), FString(TEXT("A")));
	TestEqual(TEXT("N is empty"), GetSlotEntryName(*Layout, EMarkingMenuSlot::N), FName(NAME_None));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuCustomizationSlotConflictsGoToOverflowTest, "Editor.MarkingMenus.Customization.SlotConflictsGoToOverflow", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuCustomizationSlotConflictsGoToOverflowTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::CustomizationTestHelpers;
	const FScopedTestMenu Menu("MarkingMenusTest.Customization.SlotConflictsGoToOverflow", [](UToolMenu& InMenu) { PopulateDirectionMenu(InMenu); });

	FMarkingMenuCustomization Customization;
	Customization.Overrides.Add(MakeOverride("B", EMarkingMenuSlot::N));
	Customization.UserEntries.Add(MakeScriptEntry("X", EMarkingMenuSlot::N, EMarkingMenuUserActionType::ConsoleCommand, TEXT("stat none")));

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolveCustomized(*this, Menu, FToolMenuContext(), &Customization);
	if (!Layout.IsSet())
	{
		return false;
	}

	TestEqual(TEXT("N"), GetSlotEntryName(*Layout, EMarkingMenuSlot::N), FName("B"));
	TestEqual(TEXT("Overflow"), JoinOverflowNames(*Layout), FString(TEXT("X,A")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuCustomizationFirstOverrideForNameWinsTest, "Editor.MarkingMenus.Customization.FirstOverrideForNameWins", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuCustomizationFirstOverrideForNameWinsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::CustomizationTestHelpers;
	const FScopedTestMenu Menu("MarkingMenusTest.Customization.FirstOverrideForNameWins", [](UToolMenu& InMenu) { PopulateDirectionMenu(InMenu); });

	FMarkingMenuCustomization Customization;
	Customization.Overrides.Add(MakeOverride("A", EMarkingMenuSlot::S));
	Customization.Overrides.Add(MakeOverride("A", EMarkingMenuSlot::W));

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolveCustomized(*this, Menu, FToolMenuContext(), &Customization);
	if (!Layout.IsSet())
	{
		return false;
	}

	TestEqual(TEXT("S"), GetSlotEntryName(*Layout, EMarkingMenuSlot::S), FName("A"));
	TestEqual(TEXT("W is empty"), GetSlotEntryName(*Layout, EMarkingMenuSlot::W), FName(NAME_None));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuCustomizationStaleOverrideIgnoredTest, "Editor.MarkingMenus.Customization.StaleOverrideIgnored", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuCustomizationStaleOverrideIgnoredTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::CustomizationTestHelpers;
	const FScopedTestMenu Menu("MarkingMenusTest.Customization.StaleOverrideIgnored", [](UToolMenu& InMenu) { PopulateDirectionMenu(InMenu); });

	const TOptional<FMarkingMenuLayout> Plain = GenerateAndResolveCustomized(*this, Menu, FToolMenuContext(), nullptr);

	FMarkingMenuCustomization Customization;
	Customization.Overrides.Add(MakeOverride("Missing", EMarkingMenuSlot::S));
	const TOptional<FMarkingMenuLayout> Customized = GenerateAndResolveCustomized(*this, Menu, FToolMenuContext(), &Customization);
	if (!Plain.IsSet() || !Customized.IsSet())
	{
		return false;
	}

	for (int32 SlotIndex = 0; SlotIndex < MarkingMenuRadialSlotCount; ++SlotIndex)
	{
		const EMarkingMenuSlot Slot = static_cast<EMarkingMenuSlot>(SlotIndex);
		TestEqual(*FString::Printf(TEXT("%ls matches the uncustomized layout"), LexToString(Slot)), GetSlotEntryName(*Customized, Slot), GetSlotEntryName(*Plain, Slot));
	}
	TestEqual(TEXT("Overflow"), JoinOverflowNames(*Customized), JoinOverflowNames(*Plain));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuCustomizationAutoLayoutSkipsPinnedSlotsTest, "Editor.MarkingMenus.Customization.AutoLayoutSkipsPinnedSlots", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuCustomizationAutoLayoutSkipsPinnedSlotsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::CustomizationTestHelpers;
	const FScopedTestMenu Menu("MarkingMenusTest.Customization.AutoLayoutSkipsPinnedSlots", [](UToolMenu& InMenu)
	{
		FToolMenuSection& Section = InMenu.AddSection("Main");
		AddNoOpEntry(Section, "E0");
		AddNoOpEntry(Section, "E1");
		AddNoOpEntry(Section, "E2");
	});

	FMarkingMenuCustomization Customization;
	Customization.Overrides.Add(MakeOverride("E1", EMarkingMenuSlot::N));

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolveCustomized(*this, Menu, FToolMenuContext(), &Customization);
	if (!Layout.IsSet())
	{
		return false;
	}

	TestEqual(TEXT("N"), GetSlotEntryName(*Layout, EMarkingMenuSlot::N), FName("E1"));
	TestEqual(TEXT("E"), GetSlotEntryName(*Layout, EMarkingMenuSlot::E), FName("E0"));
	TestEqual(TEXT("S"), GetSlotEntryName(*Layout, EMarkingMenuSlot::S), FName("E2"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuCustomizationUserCommandEntryResolvesThroughContextTest, "Editor.MarkingMenus.Customization.UserCommandEntryResolvesThroughContext", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuCustomizationUserCommandEntryResolvesThroughContextTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::CustomizationTestHelpers;
	FScopedTestCommands Commands;
	const TSharedPtr<FUICommandInfo> EntryCommand = FMarkingMenuTestCommands::Get().EntryCommand;
	if (!EntryCommand.IsValid())
	{
		AddError(TEXT("EntryCommand is not registered."));
		return false;
	}

	const FScopedTestMenu Menu("MarkingMenusTest.Customization.UserCommandEntryResolvesThroughContext", [](UToolMenu& InMenu) { PopulateDirectionMenu(InMenu); });

	int32 Count = 0;
	const TSharedRef<FUICommandList> CommandList = MakeShared<FUICommandList>();
	CommandList->MapAction(EntryCommand, FExecuteAction::CreateLambda([&Count]() { ++Count; }));
	FToolMenuContext Context;
	Context.AppendCommandList(CommandList);

	FMarkingMenuCustomization Customization;
	Customization.UserEntries.Add(MakeCommandEntry("User", EMarkingMenuSlot::S, "MarkingMenusTest.EntryCommand"));

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolveCustomized(*this, Menu, Context, &Customization);
	if (!Layout.IsSet())
	{
		return false;
	}

	const FMarkingMenuItem* Item = Layout->GetSlotItem(EMarkingMenuSlot::S);
	if (Item == nullptr)
	{
		AddError(TEXT("S is empty."));
		return false;
	}
	TestEqual(TEXT("S entry name"), Item->EntryName, FName("User"));
	TestEqual(TEXT("S label falls back to the command label"), Item->Label.ToString(), FString(TEXT("Test Entry")));
	TestTrue(TEXT("S is enabled"), Item->IsEnabled());
	Item->Action.Execute();
	TestEqual(TEXT("Executing S runs the mapped action"), Count, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuCustomizationUnresolvedUserEntryShownDisabledTest, "Editor.MarkingMenus.Customization.UnresolvedUserEntryShownDisabled", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuCustomizationUnresolvedUserEntryShownDisabledTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::CustomizationTestHelpers;
	// Holding the commands makes the SW entry "found but not mapped", distinct from "no such command" and "no dot".
	FScopedTestCommands Commands;
	const FScopedTestMenu Menu("MarkingMenusTest.Customization.UnresolvedUserEntryShownDisabled", [](UToolMenu& InMenu) { PopulateDirectionMenu(InMenu); });

	FMarkingMenuCustomization Customization;
	Customization.UserEntries.Add(MakeCommandEntry("NoSuchCommand", EMarkingMenuSlot::S, "NoSuchContext.NoSuchCommand"));
	Customization.UserEntries.Add(MakeCommandEntry("NoDot", EMarkingMenuSlot::W, "NoDot"));
	Customization.UserEntries.Add(MakeCommandEntry("Unmapped", EMarkingMenuSlot::SW, "MarkingMenusTest.EntryCommand"));

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolveCustomized(*this, Menu, FToolMenuContext(), &Customization);
	if (!Layout.IsSet())
	{
		return false;
	}

	static constexpr EMarkingMenuSlot UserSlots[] = { EMarkingMenuSlot::S, EMarkingMenuSlot::W, EMarkingMenuSlot::SW };
	for (const EMarkingMenuSlot UserSlot : UserSlots)
	{
		const FMarkingMenuItem* Item = Layout->GetSlotItem(UserSlot);
		if (Item == nullptr)
		{
			AddError(*FString::Printf(TEXT("%ls is empty."), LexToString(UserSlot)));
			continue;
		}
		TestTrue(*FString::Printf(TEXT("%ls has a bound ExecuteAction"), LexToString(UserSlot)), Item->Action.ExecuteAction.IsBound());
		TestFalse(*FString::Printf(TEXT("%ls is disabled"), LexToString(UserSlot)), Item->IsEnabled());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuCustomizationScriptEntriesTest, "Editor.MarkingMenus.Customization.ScriptEntries", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuCustomizationScriptEntriesTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::CustomizationTestHelpers;
	const FScopedTestMenu Menu("MarkingMenusTest.Customization.ScriptEntries", [](UToolMenu& InMenu) { PopulateDirectionMenu(InMenu); });

	FMarkingMenuCustomization Customization;
	Customization.UserEntries.Add(MakeScriptEntry("Console", EMarkingMenuSlot::S, EMarkingMenuUserActionType::ConsoleCommand, TEXT("stat none")));
	Customization.UserEntries.Add(MakeScriptEntry("Python", EMarkingMenuSlot::W, EMarkingMenuUserActionType::Python, TEXT("print(1)")));
	Customization.UserEntries.Add(MakeScriptEntry("Empty", EMarkingMenuSlot::SW, EMarkingMenuUserActionType::ConsoleCommand, FString()));

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolveCustomized(*this, Menu, FToolMenuContext(), &Customization);
	if (!Layout.IsSet())
	{
		return false;
	}

	const FMarkingMenuItem* ConsoleItem = Layout->GetSlotItem(EMarkingMenuSlot::S);
	if (ConsoleItem == nullptr)
	{
		AddError(TEXT("The console entry's slot is empty."));
		return false;
	}
	TestTrue(TEXT("Console entry is enabled"), ConsoleItem->IsEnabled());
	TestEqual(TEXT("Console entry label falls back to the script"), ConsoleItem->Label.ToString(), FString(TEXT("stat none")));

	const FMarkingMenuItem* PythonItem = Layout->GetSlotItem(EMarkingMenuSlot::W);
	if (PythonItem == nullptr)
	{
		AddError(TEXT("The Python entry's slot is empty."));
		return false;
	}
	TestEqual(TEXT("Python entry is enabled only when Python is available"), PythonItem->IsEnabled(), IsPythonAvailable());

	const FMarkingMenuItem* EmptyItem = Layout->GetSlotItem(EMarkingMenuSlot::SW);
	if (EmptyItem == nullptr)
	{
		AddError(TEXT("The empty-script entry's slot is empty."));
		return false;
	}
	TestFalse(TEXT("Empty-script entry is disabled"), EmptyItem->IsEnabled());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuCustomizationConsoleScriptSplitsIntoLinesTest, "Editor.MarkingMenus.Customization.ConsoleScriptSplitsIntoLines", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuCustomizationConsoleScriptSplitsIntoLinesTest::RunTest(const FString& Parameters)
{
	const TArray<FString> Lines = UE::MarkingMenus::Private::SplitConsoleCommandLines(TEXT("  stat fps  \n\n   \r\n\tstat unit\t\n"));
	TestEqual(TEXT("Only the two non-blank lines"), Lines.Num(), 2);
	if (Lines.Num() == 2)
	{
		TestEqual(TEXT("First line, trimmed"), Lines[0], FString(TEXT("stat fps")));
		TestEqual(TEXT("Second line, trimmed"), Lines[1], FString(TEXT("stat unit")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuCustomizationEmptyMenuStaysEmptyTest, "Editor.MarkingMenus.Customization.EmptyMenuStaysEmpty", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuCustomizationEmptyMenuStaysEmptyTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::CustomizationTestHelpers;
	const FScopedTestMenu Menu("MarkingMenusTest.Customization.EmptyMenuStaysEmpty", [](UToolMenu& InMenu)
	{
		// No action, so the entry is not usable and the menu has nothing to show.
		InMenu.AddSection("N").AddMenuEntry("Unbound", FText::FromString(TEXT("Unbound")), FText::GetEmpty(), FSlateIcon(), FUIAction());
	});

	FMarkingMenuCustomization Customization;
	Customization.UserEntries.Add(MakeScriptEntry("X", EMarkingMenuSlot::N, EMarkingMenuUserActionType::ConsoleCommand, TEXT("stat none")));

	const TOptional<FMarkingMenuLayout> Layout = GenerateAndResolveCustomized(*this, Menu, FToolMenuContext(), &Customization);
	if (!Layout.IsSet())
	{
		return false;
	}

	TestTrue(TEXT("User entries do not open an otherwise empty menu"), Layout->IsEmpty());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
