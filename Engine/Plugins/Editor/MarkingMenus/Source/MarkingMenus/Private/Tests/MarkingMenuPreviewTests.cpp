// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/UnrealString.h"
#include "Customization/MarkingMenuPreview.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Framework/Commands/UICommandList.h"
#include "Internationalization/Text.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenuTypes.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"
#include "Tests/MarkingMenuTestUtils.h"
#include "Textures/SlateIcon.h"
#include "ToolMenu.h"
#include "ToolMenuContext.h"
#include "ToolMenuSection.h"
#include "UObject/NameTypes.h"

namespace UE::MarkingMenus::Tests::PreviewTestHelpers
{
	/** Bound, because ResolveLayout drops entries without an action. */
	static void AddPreviewTestEntry(FToolMenuSection& InSection, FName InName)
	{
		InSection.AddMenuEntry(InName, FText::FromName(InName), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([]() {})));
	}

	/** N "Up" and E "Side". */
	static void PopulatePreviewTestMenu(UToolMenu& InMenu)
	{
		AddPreviewTestEntry(InMenu.AddSection("N"), "Up");
		AddPreviewTestEntry(InMenu.AddSection("E"), "Side");
	}

	static FMarkingMenuEntryOverride MakePreviewTestOverride(FName InEntryName, EMarkingMenuSlot InSlot, bool bInHidden)
	{
		FMarkingMenuEntryOverride Result;
		Result.EntryName = InEntryName;
		Result.Slot = InSlot;
		Result.bHidden = bInHidden;
		return Result;
	}

	/** Reports an error and returns false unless the slot holds InName from InSource. */
	static bool CheckPreviewSlot(FAutomationTestBase& InTest, const UE::MarkingMenus::Private::FMarkingMenuPreview& InPreview, EMarkingMenuSlot InSlot, FName InName, UE::MarkingMenus::Private::EMarkingMenuPreviewSource InSource)
	{
		const TOptional<UE::MarkingMenus::Private::FMarkingMenuPreviewItem>& Slot = InPreview.Slots[static_cast<int32>(InSlot)];
		if (!Slot.IsSet())
		{
			InTest.AddError(FString::Printf(TEXT("Slot %s is empty."), LexToString(InSlot)));
			return false;
		}
		const bool bNameMatches = Slot->Item.EntryName == InName;
		const bool bSourceMatches = Slot->Source == InSource;
		InTest.TestTrue(*FString::Printf(TEXT("Slot %s entry name"), LexToString(InSlot)), bNameMatches);
		InTest.TestTrue(*FString::Printf(TEXT("Slot %s source"), LexToString(InSlot)), bSourceMatches);
		return bNameMatches && bSourceMatches;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuPreviewMarksItemSourcesTest, "Editor.MarkingMenus.Preview.MarksItemSources", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuPreviewMarksItemSourcesTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::PreviewTestHelpers;
	FScopedTestCommands Commands;
	const TSharedPtr<FUICommandInfo> EntryCommand = FMarkingMenuTestCommands::Get().EntryCommand;
	if (!EntryCommand.IsValid())
	{
		AddError(TEXT("EntryCommand is not registered."));
		return false;
	}

	const FScopedTestMenu Menu("MarkingMenusTest.Preview.MarksItemSources", [](UToolMenu& InMenu) { PopulatePreviewTestMenu(InMenu); });

	const TSharedRef<FUICommandList> CommandList = MakeShared<FUICommandList>();
	CommandList->MapAction(EntryCommand, FExecuteAction::CreateLambda([]() {}));
	FToolMenuContext Context;
	Context.AppendCommandList(CommandList);
	const UToolMenu* GeneratedMenu = Menu.Generate(Context);
	if (GeneratedMenu == nullptr)
	{
		AddError(TEXT("Generate returned null."));
		return false;
	}

	FMarkingMenuCustomization Customization;
	Customization.MenuName = "MarkingMenusTest.Preview.MarksItemSources";
	Customization.Overrides.Add(MakePreviewTestOverride("Side", EMarkingMenuSlot::S, false));
	FMarkingMenuUserEntry UserEntry;
	UserEntry.Name = "User.1";
	UserEntry.Slot = EMarkingMenuSlot::W;
	UserEntry.ActionType = EMarkingMenuUserActionType::EditorCommand;
	UserEntry.Command = "MarkingMenusTest.EntryCommand";
	Customization.UserEntries.Add(UserEntry);

	const FMarkingMenuPreview Preview = BuildMarkingMenuPreview(*GeneratedMenu, &Customization);

	CheckPreviewSlot(*this, Preview, EMarkingMenuSlot::N, "Up", EMarkingMenuPreviewSource::Registered);
	CheckPreviewSlot(*this, Preview, EMarkingMenuSlot::S, "Side", EMarkingMenuPreviewSource::Moved);
	CheckPreviewSlot(*this, Preview, EMarkingMenuSlot::W, "User.1", EMarkingMenuPreviewSource::User);
	TestFalse(TEXT("E is empty"), Preview.Slots[static_cast<int32>(EMarkingMenuSlot::E)].IsSet());
	TestEqual(TEXT("No overflow"), Preview.Overflow.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuPreviewListsHiddenAndRegisteredEntriesTest, "Editor.MarkingMenus.Preview.ListsHiddenAndRegisteredEntries", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuPreviewListsHiddenAndRegisteredEntriesTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::PreviewTestHelpers;
	const FScopedTestMenu Menu("MarkingMenusTest.Preview.ListsHiddenAndRegisteredEntries", [](UToolMenu& InMenu) { PopulatePreviewTestMenu(InMenu); });
	const UToolMenu* GeneratedMenu = Menu.Generate(FToolMenuContext());
	if (GeneratedMenu == nullptr)
	{
		AddError(TEXT("Generate returned null."));
		return false;
	}

	FMarkingMenuCustomization Customization;
	Customization.Overrides.Add(MakePreviewTestOverride("Up", EMarkingMenuSlot::Overflow, true));

	const FMarkingMenuPreview Preview = BuildMarkingMenuPreview(*GeneratedMenu, &Customization);

	TestEqual(TEXT("One hidden entry"), Preview.HiddenEntries.Num(), 1);
	if (Preview.HiddenEntries.Num() == 1)
	{
		TestEqual(TEXT("Hidden name"), Preview.HiddenEntries[0].EntryName, FName("Up"));
		TestEqual(TEXT("Hidden label"), Preview.HiddenEntries[0].Label.ToString(), FString(TEXT("Up")));
	}
	TestEqual(TEXT("Two registered entries"), Preview.RegisteredEntries.Num(), 2);
	if (Preview.RegisteredEntries.Num() == 2)
	{
		TestEqual(TEXT("First registered"), Preview.RegisteredEntries[0].EntryName, FName("Up"));
		TestEqual(TEXT("Second registered"), Preview.RegisteredEntries[1].EntryName, FName("Side"));
	}
	TestFalse(TEXT("Up is not drawn"), Preview.Slots[static_cast<int32>(EMarkingMenuSlot::N)].IsSet());
	TestFalse(TEXT("Not empty"), Preview.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuPreviewListsStaleHiddenEntriesTest, "Editor.MarkingMenus.Preview.ListsStaleHiddenEntries", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuPreviewListsStaleHiddenEntriesTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::PreviewTestHelpers;
	const FScopedTestMenu Menu("MarkingMenusTest.Preview.ListsStaleHiddenEntries", [](UToolMenu& InMenu) { PopulatePreviewTestMenu(InMenu); });
	const UToolMenu* GeneratedMenu = Menu.Generate(FToolMenuContext());
	if (GeneratedMenu == nullptr)
	{
		AddError(TEXT("Generate returned null."));
		return false;
	}

	FMarkingMenuCustomization Customization;
	Customization.Overrides.Add(MakePreviewTestOverride("Gone", EMarkingMenuSlot::Overflow, true));

	const FMarkingMenuPreview Preview = BuildMarkingMenuPreview(*GeneratedMenu, &Customization);

	TestEqual(TEXT("One hidden entry"), Preview.HiddenEntries.Num(), 1);
	if (Preview.HiddenEntries.Num() == 1)
	{
		TestEqual(TEXT("Hidden name"), Preview.HiddenEntries[0].EntryName, FName("Gone"));
		TestEqual(TEXT("Label falls back to the name"), Preview.HiddenEntries[0].Label.ToString(), FString(TEXT("Gone")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuPreviewCustomMenuShowsUserEntriesTest, "Editor.MarkingMenus.Preview.CustomMenuShowsUserEntries", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuPreviewCustomMenuShowsUserEntriesTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::PreviewTestHelpers;
	const FScopedTestMenu Menu("MarkingMenusTest.Preview.CustomMenuShowsUserEntries", [](UToolMenu& InMenu)
	{
		InMenu.AddSection("Main").AddSeparator("Separator");
	});
	const UToolMenu* GeneratedMenu = Menu.Generate(FToolMenuContext());
	if (GeneratedMenu == nullptr)
	{
		AddError(TEXT("Generate returned null."));
		return false;
	}

	FMarkingMenuUserEntry Entry;
	Entry.Name = "Mine";
	Entry.Slot = EMarkingMenuSlot::N;
	Entry.ActionType = EMarkingMenuUserActionType::Python;
	Entry.Script = TEXT("print(1)");
	FMarkingMenuCustomization Customization;
	Customization.UserEntries.Add(Entry);

	const FMarkingMenuPreview Preview = BuildMarkingMenuPreview(*GeneratedMenu, &Customization, true);

	CheckPreviewSlot(*this, Preview, EMarkingMenuSlot::N, "Mine", EMarkingMenuPreviewSource::User);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuPreviewLeavesOutUnnamedEntriesTest, "Editor.MarkingMenus.Preview.LeavesOutUnnamedEntries", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuPreviewLeavesOutUnnamedEntriesTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::PreviewTestHelpers;

	// Unnamed, as the Cameras menu adds its cameras. The second one in E finds its slot taken and goes to Overflow.
	const FScopedTestMenu Menu("MarkingMenusTest.Preview.LeavesOutUnnamedEntries", [](UToolMenu& InMenu)
	{
		AddPreviewTestEntry(InMenu.AddSection("N"), "Up");
		FToolMenuSection& CameraSection = InMenu.AddSection("E");
		CameraSection.AddMenuEntry(NAME_None, FText::FromString(TEXT("Camera A")), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([]() {})));
		CameraSection.AddMenuEntry(NAME_None, FText::FromString(TEXT("Camera B")), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([]() {})));
	});
	const UToolMenu* GeneratedMenu = Menu.Generate(FToolMenuContext());
	if (GeneratedMenu == nullptr)
	{
		AddError(TEXT("Generate returned null."));
		return false;
	}

	const FMarkingMenuPreview Preview = BuildMarkingMenuPreview(*GeneratedMenu, nullptr);

	const TOptional<FMarkingMenuPreviewItem>& CameraSlot = Preview.Slots[static_cast<int32>(EMarkingMenuSlot::E)];
	TestTrue(TEXT("The first unnamed entry is drawn in E"), CameraSlot.IsSet());
	if (CameraSlot.IsSet())
	{
		TestTrue(TEXT("The entry in E has no name"), CameraSlot->Item.EntryName.IsNone());
	}
	TestEqual(TEXT("The second unnamed entry is drawn in Overflow"), Preview.Overflow.Num(), 1);
	TestEqual(TEXT("Only the named entry is a registered entry"), Preview.RegisteredEntries.Num(), 1);
	if (Preview.RegisteredEntries.Num() == 1)
	{
		TestEqual(TEXT("Registered entry"), Preview.RegisteredEntries[0].EntryName, FName("Up"));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
