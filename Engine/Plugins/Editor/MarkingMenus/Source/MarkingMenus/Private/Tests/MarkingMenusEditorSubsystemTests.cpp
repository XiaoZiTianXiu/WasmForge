// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/ScriptExceptionCapture.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Customization/MarkingMenuCustomizationEditing.h"
#include "Customization/MarkingMenuSettingsEdit.h"
#include "Delegates/Delegate.h"
#include "Delegates/IDelegateInstance.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Framework/Commands/InputChord.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Framework/Commands/UICommandList.h"
#include "IMarkingMenusModule.h"
#include "InputCoreTypes.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/Text.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenuScriptingTypes.h"
#include "MarkingMenuSettings.h"
#include "MarkingMenuTypes.h"
#include "MarkingMenusEditorSubsystem.h"
#include "Misc/Optional.h"
#include "Misc/ScopeExit.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Tests/MarkingMenuTestUtils.h"
#include "Textures/SlateIcon.h"
#include "ToolMenu.h"
#include "ToolMenuDelegates.h"
#include "ToolMenuOwner.h"
#include "ToolMenuSection.h"
#include "ToolMenus.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/Script.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "MarkingMenusEditorSubsystemTests"

namespace UE::MarkingMenus::Tests::ScriptingTests
{
	static const FName PlaceName("MarkingMenusTest.Place");
	static const FName NoPreviewPlaceName("MarkingMenusTest.NoPreviewPlace");
	static const FName ProvidersOwnerName("MarkingMenusTest.ScriptingProviders");
	static const FName RootMenuName("MarkingMenusTest.Scripting.Root");
	static const FName RootSubMenuName("MarkingMenusTest.Scripting.Root.Sub");
	static const FName NoPreviewMenuName("MarkingMenusTest.Scripting.NoPreview");
	static const FName RootTriggerName("MarkingMenusTest.Scripting.RootTrigger");
	static const FName NoPreviewTriggerName("MarkingMenusTest.Scripting.NoPreviewTrigger");

	/** Every function UMarkingMenusEditorSubsystem declares. Each is a PATT tool. */
	static const TCHAR* const ExpectedFunctionNames[] =
	{
		TEXT("ListMenus"),
		TEXT("GetMenu"),
		TEXT("ListPlaces"),
		TEXT("ListCommands"),
		TEXT("SetMenuKey"),
		TEXT("ResetMenuKey"),
		TEXT("SetMenuEnabled"),
		TEXT("ResetMenuLayout"),
		TEXT("MoveEntry"),
		TEXT("HideEntry"),
		TEXT("ResetEntry"),
		TEXT("AddUserEntry"),
		TEXT("UpdateUserEntry"),
		TEXT("RemoveUserEntry"),
		TEXT("CreateCustomMenu"),
		TEXT("RenameCustomMenu"),
		TEXT("SetCustomMenuOpensOver"),
		TEXT("DeleteCustomMenu"),
		TEXT("RevertToDefaults"),
	};

	/** N "North" and E "East" are command entries mapped by the place's command list; S "Sub" is a submenu whose W holds "SubWest". */
	static void ScriptingTest_PopulateRootMenu(UToolMenu& InMenu, const TSharedPtr<FUICommandInfo>& InEntryCommand)
	{
		InMenu.AddSection("N").AddMenuEntry(FName("North"), InEntryCommand, FText::FromString(TEXT("North")));
		InMenu.AddSection("E").AddMenuEntry(FName("East"), InEntryCommand, FText::FromString(TEXT("East")));
		InMenu.AddSection("S").AddSubMenu(
			"Sub",
			FText::FromString(TEXT("Sub")),
			FText::GetEmpty(),
			FNewToolMenuChoice(FNewToolMenuDelegate::CreateLambda([InEntryCommand](UToolMenu* InSubMenu)
			{
				if (InSubMenu != nullptr)
				{
					InSubMenu->AddSection("W").AddMenuEntry(FName("SubWest"), InEntryCommand, FText::FromString(TEXT("SubWest")));
				}
			})));
	}

	/**
	 * The live module with two places, MarkingMenusTest.Place (previews against the test command list) and
	 * MarkingMenusTest.NoPreviewPlace (nothing to preview against), the menus RootMenuName and NoPreviewMenuName, and a
	 * trigger for each. Everything is unregistered when it goes out of scope.
	 */
	struct FScriptingTestFixture
	{
		FScriptingTestFixture()
		{
			const TSharedPtr<FUICommandInfo> EntryCommand = FMarkingMenuTestCommands::Get().EntryCommand;
			if (!EntryCommand.IsValid())
			{
				return;
			}

			const TSharedRef<FUICommandList> CommandList = MakeShared<FUICommandList>();
			CommandList->MapAction(EntryCommand, FExecuteAction::CreateLambda([]() {}));

			// INDEX_NONE keeps the live input processor from ever matching a test place.
			const TSharedRef<FTestContextProvider> Place = MakeShared<FTestContextProvider>();
			Place->MatchIndex = INDEX_NONE;
			Place->CommandList = CommandList;
			Place->bHasPreviewContext = true;
			const TSharedRef<FTestContextProvider> NoPreviewPlace = MakeShared<FTestContextProvider>();
			NoPreviewPlace->MatchIndex = INDEX_NONE;

			IMarkingMenusModule& Module = IMarkingMenusModule::Get();
			Module.RegisterContextProvider(PlaceName, Place, 0, FToolMenuOwner(ProvidersOwnerName));
			Module.RegisterContextProvider(NoPreviewPlaceName, NoPreviewPlace, 0, FToolMenuOwner(ProvidersOwnerName));

			RootMenu.Emplace(RootMenuName, [EntryCommand](UToolMenu& InMenu)
			{
				ScriptingTest_PopulateRootMenu(InMenu, EntryCommand);
			});
			NoPreviewMenu.Emplace(NoPreviewMenuName, [](UToolMenu& InMenu)
			{
				InMenu.AddSection("N").AddMenuEntry("Only", FText::FromString(TEXT("Only")), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([]() {})));
			});

			FMarkingMenuTrigger RootTrigger = MakeTestMenuTrigger(RootTriggerName, RootMenuName, FText::FromString(TEXT("Scripting Root")));
			RootTrigger.ProviderName = PlaceName;
			FMarkingMenuTrigger NoPreviewTrigger = MakeTestMenuTrigger(NoPreviewTriggerName, NoPreviewMenuName, FText::FromString(TEXT("Scripting No Preview")));
			NoPreviewTrigger.ProviderName = NoPreviewPlaceName;
			TArray<FMarkingMenuTrigger> TestTriggers;
			TestTriggers.Add(RootTrigger);
			TestTriggers.Add(NoPreviewTrigger);
			Triggers.Emplace(TestTriggers);

			bIsRegistered = true;
		}

		~FScriptingTestFixture()
		{
			// Also removes the suggested command contexts a test registers under this owner.
			if (IMarkingMenusModule::IsAvailable())
			{
				IMarkingMenusModule::Get().UnregisterOwner(FToolMenuOwner(ProvidersOwnerName));
			}
		}

		FScriptingTestFixture(const FScriptingTestFixture&) = delete;
		FScriptingTestFixture& operator=(const FScriptingTestFixture&) = delete;

		/** The live subsystem. Null, with a test error, when it or the fixture is missing. Check GEditor first. */
		UMarkingMenusEditorSubsystem* GetSubsystem(FAutomationTestBase& InTest) const
		{
			if (!bIsRegistered)
			{
				InTest.AddError(TEXT("The test command is not registered, so the scripting test menus were not built."));
				return nullptr;
			}

			UMarkingMenusEditorSubsystem* Subsystem = GEditor != nullptr ? GEditor->GetEditorSubsystem<UMarkingMenusEditorSubsystem>() : nullptr;
			if (Subsystem == nullptr)
			{
				InTest.AddError(TEXT("The marking menus editor subsystem is not available."));
			}
			return Subsystem;
		}

	private:
		// Declared first so the commands outlive the menus whose entries use them.
		FScopedTestCommands Commands;
		TOptional<FScopedTestMenu> RootMenu;
		TOptional<FScopedTestMenu> NoPreviewMenu;
		TOptional<FScopedTestTriggers> Triggers;
		bool bIsRegistered = false;
	};

	/** Runs InCall inside a script frame, as Python and the toolset registry do, and returns the script errors it raised, one per line. */
	static FString ScriptingTest_CaptureErrors(TFunction<void()>&& InCall)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(InCall));
		return Capture.GetCapturedMessage();
	}

	/** Reports an error unless InItems[InIndex] is InEntryName, in InSlot, from InSource. */
	static void ScriptingTest_CheckItem(FAutomationTestBase& InTest, const TArray<FMarkingMenuScriptingItemInfo>& InItems, int32 InIndex, EMarkingMenuSlot InSlot, FName InEntryName, EMarkingMenuScriptingItemSource InSource)
	{
		if (!InItems.IsValidIndex(InIndex))
		{
			InTest.AddError(FString::Printf(TEXT("There is no item %d."), InIndex));
			return;
		}

		const FMarkingMenuScriptingItemInfo& Item = InItems[InIndex];
		InTest.TestEqual(*FString::Printf(TEXT("Item %d slot"), InIndex), FString(LexToString(Item.Slot)), FString(LexToString(InSlot)));
		InTest.TestEqual(*FString::Printf(TEXT("Item %d entry name"), InIndex), Item.EntryName, InEntryName);
		InTest.TestTrue(*FString::Printf(TEXT("Item %d source"), InIndex), Item.Source == InSource);
	}

	/** How many infos in InMenus are named InMenuName. */
	static int32 ScriptingTest_CountMenus(const TArray<FMarkingMenuScriptingMenuInfo>& InMenus, FName InMenuName)
	{
		int32 Count = 0;
		for (const FMarkingMenuScriptingMenuInfo& Menu : InMenus)
		{
			if (Menu.MenuName == InMenuName)
			{
				++Count;
			}
		}
		return Count;
	}

	/** The saved menu customizations and trigger overrides as text, to tell whether a call changed them. */
	static FString ScriptingTest_ExportSettings()
	{
		FString Text;
		const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>();
		if (Settings == nullptr)
		{
			return Text;
		}

		const TCHAR* const PropertyNames[] = { TEXT("Menus"), TEXT("Triggers") };
		for (const TCHAR* PropertyName : PropertyNames)
		{
			const FProperty* Property = FindFProperty<FProperty>(UMarkingMenuUserSettings::StaticClass(), PropertyName);
			if (Property != nullptr)
			{
				FString Value;
				Property->ExportText_InContainer(0, Value, Settings, nullptr, nullptr, PPF_None);
				Text += Value;
			}
		}
		return Text;
	}

	/** Counts the OnUserSettingsChanged broadcasts while it lives. */
	struct FScriptingTestBroadcastCounter
	{
		FScriptingTestBroadcastCounter()
		{
			Handle = UE::MarkingMenus::Private::OnUserSettingsChanged().AddLambda([this]()
			{
				++Count;
			});
		}

		~FScriptingTestBroadcastCounter()
		{
			UE::MarkingMenus::Private::OnUserSettingsChanged().Remove(Handle);
		}

		FScriptingTestBroadcastCounter(const FScriptingTestBroadcastCounter&) = delete;
		FScriptingTestBroadcastCounter& operator=(const FScriptingTestBroadcastCounter&) = delete;

		int32 Count = 0;

	private:
		FDelegateHandle Handle;
	};

	/**
	 * Runs InCall as a script call and reports an error unless it raised a message starting with InExpectedPrefix, changed
	 * no stored menu or trigger, and broadcast nothing. Returns the raised message.
	 */
	static FString ScriptingTest_ExpectRaise(FAutomationTestBase& InTest, const TCHAR* InExpectedPrefix, TFunction<void()>&& InCall)
	{
		const FString Before = ScriptingTest_ExportSettings();
		FScriptingTestBroadcastCounter Counter;

		// A raise also logs a LogScript warning, which automation settings may turn into an error; a negative count ignores it either way.
		InTest.AddExpectedMessagePlain(InExpectedPrefix, EAutomationExpectedMessageFlags::Contains, -1);
		const FString Errors = ScriptingTest_CaptureErrors(MoveTemp(InCall));

		InTest.TestTrue(*FString::Printf(TEXT("Raises %s"), InExpectedPrefix), Errors.StartsWith(InExpectedPrefix, ESearchCase::CaseSensitive));
		InTest.TestEqual(*FString::Printf(TEXT("%s changes no menu or trigger"), InExpectedPrefix), ScriptingTest_ExportSettings(), Before);
		InTest.TestEqual(*FString::Printf(TEXT("%s broadcasts nothing"), InExpectedPrefix), Counter.Count, 0);
		return Errors;
	}

	/** The item named InEntryName, or null. */
	static const FMarkingMenuScriptingItemInfo* ScriptingTest_FindItem(const FMarkingMenuScriptingMenuInfo& InMenu, FName InEntryName)
	{
		return InMenu.Items.FindByPredicate([InEntryName](const FMarkingMenuScriptingItemInfo& InItem)
		{
			return InItem.EntryName == InEntryName;
		});
	}

	/** Reports an error unless InEntryName is in InMenu's items at InSlot. */
	static void ScriptingTest_CheckItemSlot(FAutomationTestBase& InTest, const FMarkingMenuScriptingMenuInfo& InMenu, FName InEntryName, EMarkingMenuSlot InSlot)
	{
		const FMarkingMenuScriptingItemInfo* Item = ScriptingTest_FindItem(InMenu, InEntryName);
		InTest.TestNotNull(*FString::Printf(TEXT("%s is in the layout"), *InEntryName.ToString()), Item);
		if (Item == nullptr)
		{
			return;
		}
		InTest.TestEqual(*FString::Printf(TEXT("%s slot"), *InEntryName.ToString()), FString(LexToString(Item->Slot)), FString(LexToString(InSlot)));
	}

	/** True when InMenu lists InEntryName as hidden. */
	static bool ScriptingTest_IsHidden(const FMarkingMenuScriptingMenuInfo& InMenu, FName InEntryName)
	{
		return InMenu.HiddenEntries.ContainsByPredicate([InEntryName](const FMarkingMenuScriptingEntryInfo& InEntry)
		{
			return InEntry.EntryName == InEntryName;
		});
	}

	/** True when a trigger for the menu is registered with the module. */
	static bool ScriptingTest_HasTrigger(FName InMenuName)
	{
		return IMarkingMenusModule::Get().GetTriggers().ContainsByPredicate([InMenuName](const FMarkingMenuTrigger& InTrigger)
		{
			return InTrigger.MenuName == InMenuName;
		});
	}

	/** Drops the empty ToolMenus menu a sync registers for a custom menu id. */
	static void ScriptingTest_RemoveToolMenu(FName InMenuName)
	{
		if (UToolMenus* ToolMenus = UToolMenus::TryGet())
		{
			ToolMenus->RemoveMenu(InMenuName);
		}
	}

	/** A Python user entry for a menu's W slot. */
	static FMarkingMenuUserEntry ScriptingTest_MakePythonEntry()
	{
		FMarkingMenuUserEntry Entry;
		Entry.ActionType = EMarkingMenuUserActionType::Python;
		Entry.Script = TEXT("print(1)");
		Entry.Slot = EMarkingMenuSlot::W;
		return Entry;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusScriptingSurfaceTest, "Editor.MarkingMenus.Scripting.Surface", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusScriptingSurfaceTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests::ScriptingTests;

	if (GEditor == nullptr)
	{
		AddWarning(TEXT("GEditor is not available; skipping the scripting test."));
		return true;
	}

	const UMarkingMenusEditorSubsystem* DefaultSubsystem = GetDefault<UMarkingMenusEditorSubsystem>();
	const UMarkingMenusEditorSubsystem* LiveSubsystem = GEditor->GetEditorSubsystem<UMarkingMenusEditorSubsystem>();
	TestNotNull(TEXT("The live subsystem exists"), LiveSubsystem);
	if (DefaultSubsystem == nullptr || LiveSubsystem == nullptr)
	{
		return false;
	}

	// The toolset registry asks the class default object, which must hand every call to the live subsystem.
	TestTrue(TEXT("Tools dispatch on an instance"), DefaultSubsystem->UsesInstanceDispatch());
	TestTrue(TEXT("Tools dispatch on the live subsystem"), DefaultSubsystem->ResolveToolDispatchTarget() == LiveSubsystem);

	const UClass* SubsystemClass = UMarkingMenusEditorSubsystem::StaticClass();
	TArray<FString> DeclaredNames;
	for (TFieldIterator<UFunction> It(SubsystemClass, EFieldIteratorFlags::ExcludeSuper); It; ++It)
	{
		const UFunction* Function = *It;
		if (Function == nullptr || Function->GetOwnerClass() != SubsystemClass)
		{
			continue;
		}

		const FString FunctionName = Function->GetName();
		DeclaredNames.Add(FunctionName);
		TestTrue(*FString::Printf(TEXT("%s is PythonCallable"), *FunctionName), Function->HasMetaData(TEXT("PythonCallable")));
		TestTrue(*FString::Printf(TEXT("%s is AICallable"), *FunctionName), Function->HasMetaData(TEXT("AICallable")));
		const FString& AccessMode = Function->GetMetaData(TEXT("AIAccessMode"));
		TestTrue(*FString::Printf(TEXT("%s has an AIAccessMode of Read or Write"), *FunctionName),
			AccessMode.Equals(TEXT("Read"), ESearchCase::CaseSensitive) || AccessMode.Equals(TEXT("Write"), ESearchCase::CaseSensitive));
		TestFalse(*FString::Printf(TEXT("%s is not BlueprintCallable"), *FunctionName), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
	}

	TArray<FString> ExpectedNames;
	for (const TCHAR* ExpectedName : ExpectedFunctionNames)
	{
		ExpectedNames.Add(ExpectedName);
	}
	DeclaredNames.Sort();
	ExpectedNames.Sort();
	TestEqual(TEXT("The declared functions"), FString::Join(DeclaredNames, TEXT(", ")), FString::Join(ExpectedNames, TEXT(", ")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusScriptingListAndGetMenuTest, "Editor.MarkingMenus.Scripting.ListAndGetMenu", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusScriptingListAndGetMenuTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::ScriptingTests;

	FScopedMarkingMenuSettingsSandbox Sandbox;
	if (!Sandbox.IsValid())
	{
		AddWarning(TEXT("GEditor is not available; skipping the scripting test."));
		return true;
	}
	FScriptingTestFixture Fixture;
	UMarkingMenusEditorSubsystem* Subsystem = Fixture.GetSubsystem(*this);
	if (Subsystem == nullptr)
	{
		return false;
	}

	EditUserSettings(LOCTEXT("ListAndGetMenuSetupStep", "Move Marking Menu Entry"), [](UMarkingMenuUserSettings& InSettings)
	{
		Editing::PlaceEntry(InSettings, RootMenuName, "East", EMarkingMenuSlot::NE);

		FMarkingMenuUserEntry Entry;
		Entry.Label = FText::FromString(TEXT("Script"));
		Entry.Slot = EMarkingMenuSlot::W;
		Entry.ActionType = EMarkingMenuUserActionType::Python;
		Entry.Script = TEXT("print(1)");
		Editing::AddUserEntry(InSettings, RootMenuName, Entry);
	});

	const FMarkingMenuScriptingMenuInfo Root = Subsystem->GetMenu(RootMenuName);
	TestEqual(TEXT("Root display name"), Root.DisplayName.ToString(), FString(TEXT("Scripting Root")));
	TestFalse(TEXT("Root is built-in"), Root.bIsCustom);
	TestEqual(TEXT("Root place"), Root.Place, PlaceName);
	TestEqual(TEXT("Root key text"), Root.KeyText.ToString(), FString(TEXT("No key (won't open)")));
	TestTrue(TEXT("Root layout was read"), Root.LayoutUnavailableReason.IsEmpty());
	TestEqual(TEXT("Root item count"), Root.Items.Num(), 4);
	ScriptingTest_CheckItem(*this, Root.Items, 0, EMarkingMenuSlot::N, "North", EMarkingMenuScriptingItemSource::Registered);
	ScriptingTest_CheckItem(*this, Root.Items, 1, EMarkingMenuSlot::NE, "East", EMarkingMenuScriptingItemSource::Moved);
	ScriptingTest_CheckItem(*this, Root.Items, 2, EMarkingMenuSlot::S, "Sub", EMarkingMenuScriptingItemSource::Registered);
	ScriptingTest_CheckItem(*this, Root.Items, 3, EMarkingMenuSlot::W, "User.1", EMarkingMenuScriptingItemSource::User);
	if (Root.Items.Num() == 4)
	{
		TestEqual(TEXT("The submenu item names its submenu"), Root.Items[2].SubMenuName, RootSubMenuName);
		TestEqual(TEXT("The user entry's label"), Root.Items[3].Label.ToString(), FString(TEXT("Script")));
		TestTrue(TEXT("A command item opens no menu"), Root.Items[0].SubMenuName.IsNone());
	}
	TestEqual(TEXT("Root has one user entry"), Root.UserEntries.Num(), 1);

	const FMarkingMenuScriptingMenuInfo Sub = Subsystem->GetMenu(RootSubMenuName);
	TestEqual(TEXT("Submenu display name"), Sub.DisplayName.ToString(), FString(TEXT("Sub")));
	TestTrue(TEXT("Submenu layout was read"), Sub.LayoutUnavailableReason.IsEmpty());
	TestEqual(TEXT("Submenu item count"), Sub.Items.Num(), 1);
	ScriptingTest_CheckItem(*this, Sub.Items, 0, EMarkingMenuSlot::W, "SubWest", EMarkingMenuScriptingItemSource::Registered);

	FMarkingMenuScriptingMenuInfo Missing;
	const FString MissingErrors = ScriptingTest_CaptureErrors([Subsystem, &Missing]()
	{
		Missing = Subsystem->GetMenu("MarkingMenusTest.Scripting.Root.Missing");
	});
	TestTrue(TEXT("A missing submenu raises nothing"), MissingErrors.IsEmpty());
	TestTrue(TEXT("A missing submenu has no items"), Missing.Items.IsEmpty());
	TestTrue(TEXT("The reason names the missing submenu"), Missing.LayoutUnavailableReason.Contains(TEXT("Missing")));

	// A raise also logs a LogScript warning, which automation settings may turn into an error; a negative count ignores it either way.
	AddExpectedMessagePlain(TEXT("[NotFound:MenuName]"), EAutomationExpectedMessageFlags::Contains, -1);
	const FString UnknownErrors = ScriptingTest_CaptureErrors([Subsystem]()
	{
		Subsystem->GetMenu("MarkingMenusTest.Nope");
	});
	TestTrue(TEXT("An unknown menu raises NotFound"), UnknownErrors.StartsWith(TEXT("[NotFound:MenuName]"), ESearchCase::CaseSensitive));
	TestTrue(TEXT("The error points to ListMenus"), UnknownErrors.Contains(TEXT("ListMenus")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusScriptingLayoutUnavailableTest, "Editor.MarkingMenus.Scripting.LayoutUnavailable", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusScriptingLayoutUnavailableTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests::ScriptingTests;

	if (GEditor == nullptr)
	{
		AddWarning(TEXT("GEditor is not available; skipping the scripting test."));
		return true;
	}
	FScriptingTestFixture Fixture;
	UMarkingMenusEditorSubsystem* Subsystem = Fixture.GetSubsystem(*this);
	if (Subsystem == nullptr)
	{
		return false;
	}

	const FMarkingMenuScriptingMenuInfo NoPreview = Subsystem->GetMenu(NoPreviewMenuName);
	TestTrue(TEXT("No items without a preview context"), NoPreview.Items.IsEmpty());
	TestTrue(TEXT("The reason names the place"), NoPreview.LayoutUnavailableReason.Contains(NoPreviewPlaceName.ToString()));

	TArray<FMarkingMenuScriptingMenuInfo> Menus;
	const FString Errors = ScriptingTest_CaptureErrors([Subsystem, &Menus]()
	{
		Menus = Subsystem->ListMenus();
	});
	TestTrue(TEXT("ListMenus raises nothing"), Errors.IsEmpty());
	TestEqual(TEXT("The root menu is listed once"), ScriptingTest_CountMenus(Menus, RootMenuName), 1);
	TestEqual(TEXT("The menu without a preview is listed once"), ScriptingTest_CountMenus(Menus, NoPreviewMenuName), 1);
	for (const FMarkingMenuScriptingMenuInfo& Menu : Menus)
	{
		if (Menu.MenuName == RootMenuName)
		{
			TestTrue(TEXT("The root menu's layout was read"), Menu.LayoutUnavailableReason.IsEmpty());
		}
		else if (Menu.MenuName == NoPreviewMenuName)
		{
			TestFalse(TEXT("The menu without a preview has its own reason"), Menu.LayoutUnavailableReason.IsEmpty());
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusScriptingListPlacesTest, "Editor.MarkingMenus.Scripting.ListPlaces", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusScriptingListPlacesTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests::ScriptingTests;

	if (GEditor == nullptr)
	{
		AddWarning(TEXT("GEditor is not available; skipping the scripting test."));
		return true;
	}
	FScriptingTestFixture Fixture;
	UMarkingMenusEditorSubsystem* Subsystem = Fixture.GetSubsystem(*this);
	if (Subsystem == nullptr)
	{
		return false;
	}

	const TArray<FMarkingMenuScriptingPlaceInfo> Places = Subsystem->ListPlaces();
	TestTrue(TEXT("The test place is listed"), Places.ContainsByPredicate([](const FMarkingMenuScriptingPlaceInfo& InPlace)
	{
		return InPlace.Name == PlaceName;
	}));
	for (int32 PlaceIndex = 1; PlaceIndex < Places.Num(); ++PlaceIndex)
	{
		TestFalse(*FString::Printf(TEXT("Place %d is sorted"), PlaceIndex), Places[PlaceIndex].Name.LexicalLess(Places[PlaceIndex - 1].Name));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusScriptingListCommandsTest, "Editor.MarkingMenus.Scripting.ListCommands", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusScriptingListCommandsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests::ScriptingTests;

	if (GEditor == nullptr)
	{
		AddWarning(TEXT("GEditor is not available; skipping the scripting test."));
		return true;
	}
	FScriptingTestFixture Fixture;
	UMarkingMenusEditorSubsystem* Subsystem = Fixture.GetSubsystem(*this);
	if (Subsystem == nullptr)
	{
		return false;
	}

	IMarkingMenusModule::Get().RegisterSuggestedCommandContext(RootMenuName, FName("MarkingMenusTest"), FToolMenuOwner(ProvidersOwnerName));

	const FMarkingMenuScriptingCommandList RootCommands = Subsystem->ListCommands(RootMenuName, FString());
	TestFalse(TEXT("The root menu lists commands"), RootCommands.Commands.IsEmpty());
	if (RootCommands.Commands.IsEmpty())
	{
		return false;
	}
	TestTrue(TEXT("The first command is suggested"), RootCommands.Commands[0].bSuggested);
	TestTrue(TEXT("The first command is from the suggested context"), RootCommands.Commands[0].Command.ToString().StartsWith(TEXT("MarkingMenusTest."), ESearchCase::CaseSensitive));
	TestTrue(TEXT("At most 100 commands"), RootCommands.Commands.Num() <= 100);
	TestTrue(TEXT("TotalMatches counts every match"), RootCommands.TotalMatches >= RootCommands.Commands.Num());

	const FString SearchText(TEXT("MarkingMenusTest."));
	const FMarkingMenuScriptingCommandList Found = Subsystem->ListCommands(NAME_None, SearchText);
	TestFalse(TEXT("The search finds the test commands"), Found.Commands.IsEmpty());
	for (const FMarkingMenuScriptingCommandInfo& Command : Found.Commands)
	{
		const FString CommandText = Command.Command.ToString();
		TestTrue(*FString::Printf(TEXT("%s matches the search"), *CommandText), CommandText.Contains(SearchText) || Command.Label.ToString().Contains(SearchText));
		TestFalse(*FString::Printf(TEXT("%s is not suggested without a menu"), *CommandText), Command.bSuggested);
	}

	AddExpectedMessagePlain(TEXT("[NotFound:MenuName]"), EAutomationExpectedMessageFlags::Contains, -1);
	const FString Errors = ScriptingTest_CaptureErrors([Subsystem]()
	{
		Subsystem->ListCommands("MarkingMenusTest.Nope", FString());
	});
	TestTrue(TEXT("An unknown menu raises NotFound"), Errors.StartsWith(TEXT("[NotFound:MenuName]"), ESearchCase::CaseSensitive));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusScriptingMenuKeyTest, "Editor.MarkingMenus.Scripting.MenuKey", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusScriptingMenuKeyTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::ScriptingTests;

	FScopedMarkingMenuSettingsSandbox Sandbox;
	if (!Sandbox.IsValid())
	{
		AddWarning(TEXT("GEditor is not available; skipping the scripting test."));
		return true;
	}
	FScriptingTestFixture Fixture;
	UMarkingMenusEditorSubsystem* Subsystem = Fixture.GetSubsystem(*this);
	if (Subsystem == nullptr)
	{
		return false;
	}

	FScriptingTestBroadcastCounter Counter;

	const FMarkingMenuScriptingMenuInfo KeyInfo = Subsystem->SetMenuKey(RootMenuName, FInputChord(EKeys::K, EModifierKey::Control), EKeys::LeftMouseButton);
	TestTrue(TEXT("The chord key"), KeyInfo.Chord.Key == EKeys::K);
	TestTrue(TEXT("The chord has Control"), KeyInfo.Chord.bCtrl);
	TestTrue(TEXT("The mouse button"), KeyInfo.MouseButton == EKeys::LeftMouseButton);
	TestTrue(TEXT("The key is an override"), KeyInfo.bKeyIsOverride);
	TestEqual(TEXT("One broadcast for SetMenuKey"), Counter.Count, 1);

	const FMarkingMenuScriptingMenuInfo ResetInfo = Subsystem->ResetMenuKey(RootMenuName);
	TestFalse(TEXT("The reset key is not an override"), ResetInfo.bKeyIsOverride);
	TestEqual(TEXT("One broadcast for ResetMenuKey"), Counter.Count, 2);

	const FMarkingMenuScriptingMenuInfo DisabledInfo = Subsystem->SetMenuEnabled(RootMenuName, false);
	TestFalse(TEXT("The menu is off"), DisabledInfo.bEnabled);
	TestEqual(TEXT("One broadcast for SetMenuEnabled"), Counter.Count, 3);

	const FInputChord ValidChord(EKeys::K, EModifierKey::None);
	ScriptingTest_ExpectRaise(*this, TEXT("[InvalidArgument:Chord]"), [Subsystem]()
	{
		Subsystem->SetMenuKey(RootMenuName, FInputChord(), FKey());
	});
	ScriptingTest_ExpectRaise(*this, TEXT("[InvalidArgument:Chord]"), [Subsystem]()
	{
		Subsystem->SetMenuKey(RootMenuName, FInputChord(EKeys::LeftMouseButton, EModifierKey::None), FKey());
	});
	ScriptingTest_ExpectRaise(*this, TEXT("[InvalidArgument:Chord]"), [Subsystem]()
	{
		Subsystem->SetMenuKey(RootMenuName, FInputChord(EKeys::LeftShift, EModifierKey::None), FKey());
	});
	ScriptingTest_ExpectRaise(*this, TEXT("[InvalidArgument:MouseButton]"), [Subsystem, &ValidChord]()
	{
		Subsystem->SetMenuKey(RootMenuName, ValidChord, EKeys::ThumbMouseButton);
	});
	ScriptingTest_ExpectRaise(*this, TEXT("[NotFound:MenuName]"), [Subsystem, &ValidChord]()
	{
		Subsystem->SetMenuKey(RootSubMenuName, ValidChord, FKey());
	});
	ScriptingTest_ExpectRaise(*this, TEXT("[NotFound:MenuName]"), [Subsystem]()
	{
		Subsystem->ResetMenuKey(RootSubMenuName);
	});
	ScriptingTest_ExpectRaise(*this, TEXT("[NotFound:MenuName]"), [Subsystem]()
	{
		Subsystem->SetMenuEnabled(RootSubMenuName, true);
	});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusScriptingSharedMenuTriggersTest, "Editor.MarkingMenus.Scripting.SharedMenuTriggers", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusScriptingSharedMenuTriggersTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::ScriptingTests;

	FScopedMarkingMenuSettingsSandbox Sandbox;
	if (!Sandbox.IsValid())
	{
		AddWarning(TEXT("GEditor is not available; skipping the scripting test."));
		return true;
	}
	FScriptingTestFixture Fixture;
	UMarkingMenusEditorSubsystem* Subsystem = Fixture.GetSubsystem(*this);
	if (Subsystem == nullptr)
	{
		return false;
	}

	// Under the fixture's owner, not a second FScopedTestTriggers, so the fixture's destructor removes it.
	const FName SecondTriggerName("MarkingMenusTest.Scripting.SecondRootTrigger");
	FMarkingMenuTrigger SecondTrigger = MakeTestMenuTrigger(SecondTriggerName, RootMenuName, FText::FromString(TEXT("Scripting Root Second")));
	SecondTrigger.ProviderName = NoPreviewPlaceName;
	IMarkingMenusModule::Get().RegisterTrigger(SecondTrigger, FToolMenuOwner(ProvidersOwnerName));

	const FMarkingMenuScriptingMenuInfo RootInfo = Subsystem->GetMenu(RootMenuName);
	if (!TestEqual(TEXT("The root menu lists both triggers"), RootInfo.Triggers.Num(), 2))
	{
		return false;
	}
	TestEqual(TEXT("The first trigger"), RootInfo.Triggers[0].Name, RootTriggerName);
	TestEqual(TEXT("The second trigger"), RootInfo.Triggers[1].Name, SecondTriggerName);
	TestEqual(TEXT("The second trigger's place"), RootInfo.Triggers[1].Place, NoPreviewPlaceName);
	TestEqual(TEXT("The second trigger's display name"), RootInfo.Triggers[1].DisplayName.ToString(), FString(TEXT("Scripting Root Second")));
	TestEqual(TEXT("The menu is listed once"), ScriptingTest_CountMenus(Subsystem->ListMenus(), RootMenuName), 1);
	TestTrue(TEXT("A submenu has no triggers"), Subsystem->GetMenu(RootSubMenuName).Triggers.IsEmpty());

	FScriptingTestBroadcastCounter Counter;

	const FMarkingMenuScriptingMenuInfo KeyInfo = Subsystem->SetMenuKey(RootMenuName, FInputChord(EKeys::K, EModifierKey::Control), EKeys::LeftMouseButton, SecondTriggerName);
	if (TestEqual(TEXT("The key keeps both triggers listed"), KeyInfo.Triggers.Num(), 2))
	{
		TestTrue(TEXT("The second trigger has the key"), KeyInfo.Triggers[1].Chord.Key == EKeys::K);
		TestTrue(TEXT("The second trigger's key is an override"), KeyInfo.Triggers[1].bKeyIsOverride);
		TestFalse(TEXT("The first trigger's key is not an override"), KeyInfo.Triggers[0].bKeyIsOverride);
	}
	TestFalse(TEXT("The menu's key fields still describe the first trigger"), KeyInfo.bKeyIsOverride);
	TestEqual(TEXT("One broadcast for SetMenuKey on one trigger"), Counter.Count, 1);

	const FMarkingMenuScriptingMenuInfo DisabledInfo = Subsystem->SetMenuEnabled(RootMenuName, false, SecondTriggerName);
	if (TestEqual(TEXT("The disable keeps both triggers listed"), DisabledInfo.Triggers.Num(), 2))
	{
		TestFalse(TEXT("The second trigger is off"), DisabledInfo.Triggers[1].bEnabled);
		TestTrue(TEXT("The first trigger is on"), DisabledInfo.Triggers[0].bEnabled);
	}
	TestTrue(TEXT("The menu's enabled still describes the first trigger"), DisabledInfo.bEnabled);

	const FMarkingMenuScriptingMenuInfo ResetInfo = Subsystem->ResetMenuKey(RootMenuName, SecondTriggerName);
	if (TestEqual(TEXT("The reset keeps both triggers listed"), ResetInfo.Triggers.Num(), 2))
	{
		TestFalse(TEXT("The second trigger's key is no longer an override"), ResetInfo.Triggers[1].bKeyIsOverride);
	}

	const int32 CountBeforeAll = Counter.Count;
	const FMarkingMenuScriptingMenuInfo AllKeyInfo = Subsystem->SetMenuKey(RootMenuName, FInputChord(EKeys::J, EModifierKey::None), FKey());
	if (TestEqual(TEXT("The key for every trigger keeps both listed"), AllKeyInfo.Triggers.Num(), 2))
	{
		for (const FMarkingMenuScriptingTriggerInfo& TriggerInfo : AllKeyInfo.Triggers)
		{
			TestTrue(*FString::Printf(TEXT("%s has the key"), *TriggerInfo.Name.ToString()), TriggerInfo.Chord.Key == EKeys::J);
			TestTrue(*FString::Printf(TEXT("%s's key is an override"), *TriggerInfo.Name.ToString()), TriggerInfo.bKeyIsOverride);
		}
	}
	TestEqual(TEXT("One broadcast for SetMenuKey on every trigger"), Counter.Count, CountBeforeAll + 1);

	const FMarkingMenuScriptingMenuInfo AllDisabledInfo = Subsystem->SetMenuEnabled(RootMenuName, false);
	if (TestEqual(TEXT("The disable for every trigger keeps both listed"), AllDisabledInfo.Triggers.Num(), 2))
	{
		for (const FMarkingMenuScriptingTriggerInfo& TriggerInfo : AllDisabledInfo.Triggers)
		{
			TestFalse(*FString::Printf(TEXT("%s is off"), *TriggerInfo.Name.ToString()), TriggerInfo.bEnabled);
		}
	}

	const FName UnknownTriggerName("MarkingMenusTest.Nope");
	const FString SetKeyErrors = ScriptingTest_ExpectRaise(*this, TEXT("[NotFound:TriggerName]"), [Subsystem, UnknownTriggerName]()
	{
		Subsystem->SetMenuKey(RootMenuName, FInputChord(EKeys::K, EModifierKey::None), FKey(), UnknownTriggerName);
	});
	TestTrue(TEXT("The message lists the first trigger"), SetKeyErrors.Contains(RootTriggerName.ToString()));
	TestTrue(TEXT("The message lists the second trigger"), SetKeyErrors.Contains(SecondTriggerName.ToString()));

	// A real trigger, but of another menu.
	ScriptingTest_ExpectRaise(*this, TEXT("[NotFound:TriggerName]"), [Subsystem]()
	{
		Subsystem->ResetMenuKey(RootMenuName, NoPreviewTriggerName);
	});
	ScriptingTest_ExpectRaise(*this, TEXT("[NotFound:TriggerName]"), [Subsystem, UnknownTriggerName]()
	{
		Subsystem->SetMenuEnabled(RootMenuName, true, UnknownTriggerName);
	});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusScriptingBuiltInEntriesTest, "Editor.MarkingMenus.Scripting.BuiltInEntries", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusScriptingBuiltInEntriesTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::ScriptingTests;

	FScopedMarkingMenuSettingsSandbox Sandbox;
	if (!Sandbox.IsValid())
	{
		AddWarning(TEXT("GEditor is not available; skipping the scripting test."));
		return true;
	}
	FScriptingTestFixture Fixture;
	UMarkingMenusEditorSubsystem* Subsystem = Fixture.GetSubsystem(*this);
	if (Subsystem == nullptr)
	{
		return false;
	}

	FScriptingTestBroadcastCounter Counter;

	const FMarkingMenuScriptingMenuInfo Moved = Subsystem->MoveEntry(RootMenuName, "North", EMarkingMenuSlot::E);
	ScriptingTest_CheckItem(*this, Moved.Items, 0, EMarkingMenuSlot::E, "North", EMarkingMenuScriptingItemSource::Moved);
	ScriptingTest_CheckItemSlot(*this, Moved, "East", EMarkingMenuSlot::Overflow);
	TestEqual(TEXT("One broadcast for MoveEntry"), Counter.Count, 1);

	const FMarkingMenuScriptingMenuInfo Hidden = Subsystem->HideEntry(RootMenuName, "North");
	TestTrue(TEXT("North is hidden"), ScriptingTest_IsHidden(Hidden, "North"));
	TestTrue(TEXT("North is not in the layout"), ScriptingTest_FindItem(Hidden, "North") == nullptr);
	TestEqual(TEXT("One broadcast for HideEntry"), Counter.Count, 2);

	const FMarkingMenuScriptingMenuInfo Replaced = Subsystem->MoveEntry(RootMenuName, "North", EMarkingMenuSlot::N);
	ScriptingTest_CheckItemSlot(*this, Replaced, "North", EMarkingMenuSlot::N);
	TestFalse(TEXT("North is shown again"), ScriptingTest_IsHidden(Replaced, "North"));
	TestEqual(TEXT("One broadcast for the second MoveEntry"), Counter.Count, 3);

	const FMarkingMenuScriptingMenuInfo Reset = Subsystem->ResetEntry(RootMenuName, "North");
	ScriptingTest_CheckItem(*this, Reset.Items, 0, EMarkingMenuSlot::N, "North", EMarkingMenuScriptingItemSource::Registered);
	TestEqual(TEXT("One broadcast for ResetEntry"), Counter.Count, 4);

	// The edit a stale override comes from: the entry has since left the menu.
	EditUserSettings(LOCTEXT("BuiltInEntriesStaleStep", "Clear Marking Menu Slot"), [](UMarkingMenuUserSettings& InSettings)
	{
		Editing::HideEntry(InSettings, RootMenuName, "Gone");
	});
	const FMarkingMenuScriptingMenuInfo WithStale = Subsystem->GetMenu(RootMenuName);
	TestTrue(TEXT("The stale hidden entry is listed"), ScriptingTest_IsHidden(WithStale, "Gone"));
	const FMarkingMenuScriptingMenuInfo StaleReset = Subsystem->ResetEntry(RootMenuName, "Gone");
	TestFalse(TEXT("ResetEntry clears the stale hidden entry"), ScriptingTest_IsHidden(StaleReset, "Gone"));
	TestEqual(TEXT("One broadcast for resetting the stale entry"), Counter.Count, 5);

	Subsystem->MoveEntry(RootMenuName, "North", EMarkingMenuSlot::E);
	const FMarkingMenuScriptingMenuInfo LayoutReset = Subsystem->ResetMenuLayout(RootMenuName);
	TestEqual(TEXT("Two broadcasts after ResetMenuLayout"), Counter.Count, 7);
	TestEqual(TEXT("The registered layout is back"), LayoutReset.Items.Num(), 3);
	ScriptingTest_CheckItem(*this, LayoutReset.Items, 0, EMarkingMenuSlot::N, "North", EMarkingMenuScriptingItemSource::Registered);
	ScriptingTest_CheckItem(*this, LayoutReset.Items, 1, EMarkingMenuSlot::E, "East", EMarkingMenuScriptingItemSource::Registered);
	ScriptingTest_CheckItem(*this, LayoutReset.Items, 2, EMarkingMenuSlot::S, "Sub", EMarkingMenuScriptingItemSource::Registered);
	TestTrue(TEXT("Nothing is hidden"), LayoutReset.HiddenEntries.IsEmpty());

	FMarkingMenuUserEntry UserEntry;
	UserEntry.ActionType = EMarkingMenuUserActionType::Python;
	UserEntry.Script = TEXT("print(1)");
	UserEntry.Slot = EMarkingMenuSlot::W;
	const FName UserEntryName = Subsystem->AddUserEntry(RootMenuName, UserEntry).Name;

	ScriptingTest_ExpectRaise(*this, TEXT("[NotFound:EntryName]"), [Subsystem]()
	{
		Subsystem->MoveEntry(RootMenuName, "NoSuchEntry", EMarkingMenuSlot::N);
	});
	ScriptingTest_ExpectRaise(*this, TEXT("[InvalidArgument:EntryName]"), [Subsystem, UserEntryName]()
	{
		Subsystem->HideEntry(RootMenuName, UserEntryName);
	});
	ScriptingTest_ExpectRaise(*this, TEXT("[InvalidArgument:EntryName]"), [Subsystem, UserEntryName]()
	{
		Subsystem->ResetEntry(RootMenuName, UserEntryName);
	});
	const FString NoPreviewErrors = ScriptingTest_ExpectRaise(*this, TEXT("[NotFound:EntryName]"), [Subsystem]()
	{
		Subsystem->MoveEntry(NoPreviewMenuName, "Only", EMarkingMenuSlot::S);
	});
	TestTrue(TEXT("The reason names the place"), NoPreviewErrors.Contains(NoPreviewPlaceName.ToString()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusScriptingUnnamedEntriesTest, "Editor.MarkingMenus.Scripting.UnnamedEntries", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusScriptingUnnamedEntriesTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::ScriptingTests;

	FScopedMarkingMenuSettingsSandbox Sandbox;
	if (!Sandbox.IsValid())
	{
		AddWarning(TEXT("GEditor is not available; skipping the scripting test."));
		return true;
	}
	FScriptingTestFixture Fixture;
	UMarkingMenusEditorSubsystem* Subsystem = Fixture.GetSubsystem(*this);
	if (Subsystem == nullptr)
	{
		return false;
	}

	// Unnamed, as the Cameras menu adds its cameras. The fixture's owner also takes the trigger away at the end.
	const FName UnnamedMenuName("MarkingMenusTest.Scripting.Unnamed");
	const FScopedTestMenu UnnamedMenu(UnnamedMenuName, [](UToolMenu& InMenu)
	{
		InMenu.AddSection("N").AddMenuEntry(NAME_None, FText::FromString(TEXT("Camera")), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([]() {})));
	});
	FMarkingMenuTrigger UnnamedTrigger = MakeTestMenuTrigger("MarkingMenusTest.Scripting.UnnamedTrigger", UnnamedMenuName, FText::FromString(TEXT("Scripting Unnamed")));
	UnnamedTrigger.ProviderName = PlaceName;
	IMarkingMenusModule::Get().RegisterTrigger(UnnamedTrigger, FToolMenuOwner(ProvidersOwnerName));

	const FMarkingMenuScriptingMenuInfo Menu = Subsystem->GetMenu(UnnamedMenuName);
	TestEqual(TEXT("The unnamed entry is listed"), Menu.Items.Num(), 1);
	if (Menu.Items.Num() == 1)
	{
		TestTrue(TEXT("The listed entry has no name"), Menu.Items[0].EntryName.IsNone());
	}

	ScriptingTest_ExpectRaise(*this, TEXT("[InvalidArgument:EntryName]"), [Subsystem, UnnamedMenuName]()
	{
		Subsystem->MoveEntry(UnnamedMenuName, NAME_None, EMarkingMenuSlot::E);
	});
	ScriptingTest_ExpectRaise(*this, TEXT("[InvalidArgument:EntryName]"), [Subsystem, UnnamedMenuName]()
	{
		Subsystem->HideEntry(UnnamedMenuName, NAME_None);
	});
	ScriptingTest_ExpectRaise(*this, TEXT("[InvalidArgument:EntryName]"), [Subsystem, UnnamedMenuName]()
	{
		Subsystem->ResetEntry(UnnamedMenuName, NAME_None);
	});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusScriptingUserEntriesTest, "Editor.MarkingMenus.Scripting.UserEntries", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusScriptingUserEntriesTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::ScriptingTests;

	FScopedMarkingMenuSettingsSandbox Sandbox;
	if (!Sandbox.IsValid())
	{
		AddWarning(TEXT("GEditor is not available; skipping the scripting test."));
		return true;
	}
	FScriptingTestFixture Fixture;
	UMarkingMenusEditorSubsystem* Subsystem = Fixture.GetSubsystem(*this);
	if (Subsystem == nullptr)
	{
		return false;
	}

	FScriptingTestBroadcastCounter Counter;

	FMarkingMenuUserEntry NewEntry;
	NewEntry.ActionType = EMarkingMenuUserActionType::Python;
	NewEntry.Script = TEXT("print(1)");
	NewEntry.Slot = EMarkingMenuSlot::W;
	NewEntry.Label = FText::FromString(TEXT("P"));
	const FMarkingMenuUserEntry Stored = Subsystem->AddUserEntry(RootMenuName, NewEntry);
	TestEqual(TEXT("The stored entry's name"), Stored.Name, FName("User.1"));
	TestEqual(TEXT("One broadcast for AddUserEntry"), Counter.Count, 1);

	const FMarkingMenuScriptingMenuInfo Added = Subsystem->GetMenu(RootMenuName);
	ScriptingTest_CheckItemSlot(*this, Added, "User.1", EMarkingMenuSlot::W);
	const FMarkingMenuScriptingItemInfo* AddedItem = ScriptingTest_FindItem(Added, "User.1");
	if (AddedItem != nullptr)
	{
		TestEqual(TEXT("The added entry's label"), AddedItem->Label.ToString(), FString(TEXT("P")));
		TestTrue(TEXT("The added entry is a user entry"), AddedItem->Source == EMarkingMenuScriptingItemSource::User);
	}

	FMarkingMenuUserEntry Edited = Stored;
	Edited.Label = FText::FromString(TEXT("Q"));
	Edited.Slot = EMarkingMenuSlot::SW;
	const FMarkingMenuScriptingMenuInfo Updated = Subsystem->UpdateUserEntry(RootMenuName, Edited);
	ScriptingTest_CheckItemSlot(*this, Updated, "User.1", EMarkingMenuSlot::SW);
	const FMarkingMenuScriptingItemInfo* UpdatedItem = ScriptingTest_FindItem(Updated, "User.1");
	if (UpdatedItem != nullptr)
	{
		TestEqual(TEXT("The updated entry's label"), UpdatedItem->Label.ToString(), FString(TEXT("Q")));
	}
	TestEqual(TEXT("One broadcast for UpdateUserEntry"), Counter.Count, 2);

	const FMarkingMenuScriptingMenuInfo Moved = Subsystem->MoveEntry(RootMenuName, "User.1", EMarkingMenuSlot::Overflow);
	ScriptingTest_CheckItemSlot(*this, Moved, "User.1", EMarkingMenuSlot::Overflow);
	TestEqual(TEXT("One broadcast for MoveEntry"), Counter.Count, 3);

	const FMarkingMenuScriptingMenuInfo Removed = Subsystem->RemoveUserEntry(RootMenuName, "User.1");
	TestTrue(TEXT("The removed entry is gone from the layout"), ScriptingTest_FindItem(Removed, "User.1") == nullptr);
	TestTrue(TEXT("The removed entry is gone from the stored entries"), Removed.UserEntries.IsEmpty());
	TestEqual(TEXT("One broadcast for RemoveUserEntry"), Counter.Count, 4);

	FMarkingMenuUserEntry MenuEntry;
	MenuEntry.ActionType = EMarkingMenuUserActionType::Menu;
	MenuEntry.Slot = EMarkingMenuSlot::N;
	MenuEntry.SubMenu = NoPreviewMenuName;
	const FMarkingMenuUserEntry StoredMenuEntry = Subsystem->AddUserEntry(RootMenuName, MenuEntry);
	const FMarkingMenuScriptingMenuInfo WithMenuEntry = Subsystem->GetMenu(RootMenuName);
	ScriptingTest_CheckItemSlot(*this, WithMenuEntry, StoredMenuEntry.Name, EMarkingMenuSlot::N);
	const FMarkingMenuScriptingItemInfo* MenuItem = ScriptingTest_FindItem(WithMenuEntry, StoredMenuEntry.Name);
	if (MenuItem != nullptr)
	{
		TestEqual(TEXT("The Marking Menu item names its target"), MenuItem->SubMenuName, NoPreviewMenuName);
	}

	// The subsystem refuses an entry with no target, so one from an older or hand-edited config is set up through the edit path.
	FName TargetlessName;
	EditUserSettings(LOCTEXT("UserEntriesTargetlessStep", "Add Marking Menu Entry"), [&TargetlessName](UMarkingMenuUserSettings& InSettings)
	{
		FMarkingMenuUserEntry TargetlessEntry;
		TargetlessEntry.ActionType = EMarkingMenuUserActionType::Menu;
		TargetlessEntry.Slot = EMarkingMenuSlot::E;
		TargetlessName = Editing::AddUserEntry(InSettings, RootMenuName, TargetlessEntry);
	});
	const FMarkingMenuScriptingMenuInfo WithTargetless = Subsystem->GetMenu(RootMenuName);
	const FMarkingMenuScriptingItemInfo* TargetlessItem = ScriptingTest_FindItem(WithTargetless, TargetlessName);
	TestNotNull(TEXT("The targetless Marking Menu entry is in the layout"), TargetlessItem);
	if (TargetlessItem != nullptr)
	{
		TestTrue(TEXT("The targetless Marking Menu item opens no menu"), TargetlessItem->SubMenuName.IsNone());
	}

	FMarkingMenuUserEntry UnknownCommand;
	UnknownCommand.ActionType = EMarkingMenuUserActionType::EditorCommand;
	UnknownCommand.Command = "NoSuchContext.NoSuchCommand";
	ScriptingTest_ExpectRaise(*this, TEXT("[NotFound:Entry]"), [Subsystem, &UnknownCommand]()
	{
		Subsystem->AddUserEntry(RootMenuName, UnknownCommand);
	});

	FMarkingMenuUserEntry BlankScript;
	BlankScript.ActionType = EMarkingMenuUserActionType::Python;
	BlankScript.Script = TEXT("  ");
	ScriptingTest_ExpectRaise(*this, TEXT("[InvalidArgument:Entry]"), [Subsystem, &BlankScript]()
	{
		Subsystem->AddUserEntry(RootMenuName, BlankScript);
	});

	FMarkingMenuUserEntry OverflowMenuEntry;
	OverflowMenuEntry.ActionType = EMarkingMenuUserActionType::Menu;
	OverflowMenuEntry.SubMenu = NoPreviewMenuName;
	ScriptingTest_ExpectRaise(*this, TEXT("[InvalidArgument:Entry]"), [Subsystem, &OverflowMenuEntry]()
	{
		Subsystem->AddUserEntry(RootMenuName, OverflowMenuEntry);
	});

	FMarkingMenuUserEntry OwnMenuEntry;
	OwnMenuEntry.ActionType = EMarkingMenuUserActionType::Menu;
	OwnMenuEntry.Slot = EMarkingMenuSlot::N;
	OwnMenuEntry.SubMenu = RootMenuName;
	ScriptingTest_ExpectRaise(*this, TEXT("[InvalidArgument:Entry]"), [Subsystem, &OwnMenuEntry]()
	{
		Subsystem->AddUserEntry(RootMenuName, OwnMenuEntry);
	});

	FMarkingMenuUserEntry NoTargetEntry;
	NoTargetEntry.ActionType = EMarkingMenuUserActionType::Menu;
	NoTargetEntry.Slot = EMarkingMenuSlot::N;
	ScriptingTest_ExpectRaise(*this, TEXT("[InvalidArgument:Entry]"), [Subsystem, &NoTargetEntry]()
	{
		Subsystem->AddUserEntry(RootMenuName, NoTargetEntry);
	});

	FMarkingMenuUserEntry NoSuchMenuEntry;
	NoSuchMenuEntry.ActionType = EMarkingMenuUserActionType::Menu;
	NoSuchMenuEntry.Slot = EMarkingMenuSlot::N;
	NoSuchMenuEntry.SubMenu = "MarkingMenusTest.NoSuchMenu";
	ScriptingTest_ExpectRaise(*this, TEXT("[NotFound:Entry]"), [Subsystem, &NoSuchMenuEntry]()
	{
		Subsystem->AddUserEntry(RootMenuName, NoSuchMenuEntry);
	});

	const FName MenuEntryName = StoredMenuEntry.Name;
	ScriptingTest_ExpectRaise(*this, TEXT("[InvalidArgument:Slot]"), [Subsystem, MenuEntryName]()
	{
		Subsystem->MoveEntry(RootMenuName, MenuEntryName, EMarkingMenuSlot::Overflow);
	});

	FMarkingMenuUserEntry MissingEntry = NewEntry;
	MissingEntry.Name = "User.9";
	ScriptingTest_ExpectRaise(*this, TEXT("[NotFound:Entry]"), [Subsystem, &MissingEntry]()
	{
		Subsystem->UpdateUserEntry(RootMenuName, MissingEntry);
	});
	ScriptingTest_ExpectRaise(*this, TEXT("[NotFound:EntryName]"), [Subsystem]()
	{
		Subsystem->RemoveUserEntry(RootMenuName, "User.9");
	});

	// Adding, editing and moving warn; removing doesn't, so a mistyped submenu can be cleaned up quietly.
	const FName MissingSubMenuName("MarkingMenusTest.Scripting.Root.Missing");
	AddExpectedMessage(TEXT("Marking menu 'MarkingMenusTest.Scripting.Root.Missing' can't be read right now"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3, false);
	const FMarkingMenuUserEntry StoredInMissing = Subsystem->AddUserEntry(MissingSubMenuName, NewEntry);
	TestFalse(TEXT("A submenu that can't be read still takes the entry"), StoredInMissing.Name.IsNone());
	FMarkingMenuUserEntry EditedInMissing = StoredInMissing;
	EditedInMissing.Label = FText::FromString(TEXT("R"));
	Subsystem->UpdateUserEntry(MissingSubMenuName, EditedInMissing);
	Subsystem->MoveEntry(MissingSubMenuName, StoredInMissing.Name, EMarkingMenuSlot::E);
	const FMarkingMenuScriptingMenuInfo RemovedFromMissing = Subsystem->RemoveUserEntry(MissingSubMenuName, StoredInMissing.Name);
	TestTrue(TEXT("The entry is removed from the submenu that can't be read"), RemovedFromMissing.UserEntries.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusScriptingCustomMenusTest, "Editor.MarkingMenus.Scripting.CustomMenus", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusScriptingCustomMenusTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::ScriptingTests;

	FScopedMarkingMenuSettingsSandbox Sandbox;
	if (!Sandbox.IsValid())
	{
		AddWarning(TEXT("GEditor is not available; skipping the scripting test."));
		return true;
	}
	FScriptingTestFixture Fixture;
	UMarkingMenusEditorSubsystem* Subsystem = Fixture.GetSubsystem(*this);
	if (Subsystem == nullptr)
	{
		return false;
	}

	FScriptingTestBroadcastCounter Counter;
	const int32 UndoCountBefore = Sandbox.GetUndoCount();

	const FMarkingMenuScriptingMenuInfo Default = Subsystem->CreateCustomMenu(FText::GetEmpty(), NAME_None);
	const FName DefaultMenuName = Default.MenuName;
	ON_SCOPE_EXIT
	{
		ScriptingTest_RemoveToolMenu(DefaultMenuName);
	};
	TestTrue(TEXT("The default menu is custom"), Default.bIsCustom);
	TestTrue(TEXT("The default menu id"), Default.MenuName.ToString().StartsWith(TEXT("MarkingMenus.Custom."), ESearchCase::CaseSensitive));
	TestTrue(TEXT("The default display name"), Default.DisplayName.ToString().StartsWith(TEXT("Custom Marking Menu"), ESearchCase::CaseSensitive));
	TestEqual(TEXT("The default place"), Default.Place, Editing::GetDefaultCustomMenuProvider(IMarkingMenusModule::Get().GetContextProviderNames()));
	TestEqual(TEXT("Creating is one undo step"), Sandbox.GetUndoCount(), UndoCountBefore + 1);
	TestEqual(TEXT("One broadcast for CreateCustomMenu"), Counter.Count, 1);

	const FMarkingMenuScriptingMenuInfo Created = Subsystem->CreateCustomMenu(FText::FromString(TEXT("Anim")), PlaceName);
	const FName CreatedName = Created.MenuName;
	ON_SCOPE_EXIT
	{
		ScriptingTest_RemoveToolMenu(CreatedName);
	};
	TestEqual(TEXT("The display name"), Created.DisplayName.ToString(), FString(TEXT("Anim")));
	TestEqual(TEXT("The place"), Created.Place, PlaceName);
	TestTrue(TEXT("A new menu has no items"), Created.Items.IsEmpty());
	TestTrue(TEXT("A new menu can be read"), Created.LayoutUnavailableReason.IsEmpty());
	TestEqual(TEXT("Naming at creation is still one undo step"), Sandbox.GetUndoCount(), UndoCountBefore + 2);

	const FMarkingMenuScriptingMenuInfo Renamed = Subsystem->RenameCustomMenu(CreatedName, FText::FromString(TEXT("Anim 2")));
	TestEqual(TEXT("The new display name"), Renamed.DisplayName.ToString(), FString(TEXT("Anim 2")));
	const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>();
	const FMarkingMenuCustomMenu* Stored = Settings != nullptr ? Settings->FindCustomMenu(CreatedName) : nullptr;
	TestNotNull(TEXT("The menu is stored"), Stored);
	if (Stored == nullptr)
	{
		return false;
	}
	TestEqual(TEXT("The stored display name"), Stored->DisplayName.ToString(), FString(TEXT("Anim 2")));

	const FMarkingMenuScriptingMenuInfo Moved = Subsystem->SetCustomMenuOpensOver(CreatedName, NoPreviewPlaceName);
	TestEqual(TEXT("The new place"), Moved.Place, NoPreviewPlaceName);

	FMarkingMenuUserEntry MenuEntry;
	MenuEntry.ActionType = EMarkingMenuUserActionType::Menu;
	MenuEntry.Slot = EMarkingMenuSlot::N;
	MenuEntry.SubMenu = CreatedName;
	Subsystem->AddUserEntry(RootMenuName, MenuEntry);
	TestEqual(TEXT("Root has the Menu entry"), Subsystem->GetMenu(RootMenuName).UserEntries.Num(), 1);

	Subsystem->DeleteCustomMenu(CreatedName);
	ScriptingTest_ExpectRaise(*this, TEXT("[NotFound:MenuName]"), [Subsystem, CreatedName]()
	{
		Subsystem->GetMenu(CreatedName);
	});
	TestTrue(TEXT("Root's entry that opened the menu is gone"), Subsystem->GetMenu(RootMenuName).UserEntries.IsEmpty());

	ScriptingTest_ExpectRaise(*this, TEXT("[InvalidArgument:DisplayName]"), [Subsystem, DefaultName = Default.MenuName]()
	{
		Subsystem->RenameCustomMenu(DefaultName, FText::FromString(TEXT("   ")));
	});
	ScriptingTest_ExpectRaise(*this, TEXT("[InvalidArgument:MenuName]"), [Subsystem]()
	{
		Subsystem->RenameCustomMenu(RootMenuName, FText::FromString(TEXT("X")));
	});
	ScriptingTest_ExpectRaise(*this, TEXT("[InvalidArgument:MenuName]"), [Subsystem]()
	{
		Subsystem->DeleteCustomMenu(RootMenuName);
	});
	ScriptingTest_ExpectRaise(*this, TEXT("[NotFound:MenuName]"), [Subsystem]()
	{
		Subsystem->DeleteCustomMenu("MarkingMenusTest.Nope");
	});
	ScriptingTest_ExpectRaise(*this, TEXT("[NotFound:Place]"), [Subsystem]()
	{
		Subsystem->CreateCustomMenu(FText::FromString(TEXT("X")), "MarkingMenusTest.Nope");
	});
	ScriptingTest_ExpectRaise(*this, TEXT("[NotFound:Place]"), [Subsystem, DefaultName = Default.MenuName]()
	{
		Subsystem->SetCustomMenuOpensOver(DefaultName, "MarkingMenusTest.Nope");
	});
	ScriptingTest_ExpectRaise(*this, TEXT("[InvalidArgument:MenuName]"), [Subsystem]()
	{
		Subsystem->SetCustomMenuOpensOver(RootMenuName, PlaceName);
	});
	ScriptingTest_ExpectRaise(*this, TEXT("[NotFound:MenuName]"), [Subsystem]()
	{
		Subsystem->RenameCustomMenu("MarkingMenusTest.NoSuchMenu", FText::FromString(TEXT("X")));
	});

	// Whitespace means the default name.
	const FMarkingMenuScriptingMenuInfo Blank = Subsystem->CreateCustomMenu(FText::FromString(TEXT("   ")), NAME_None);
	const FName BlankMenuName = Blank.MenuName;
	ON_SCOPE_EXIT
	{
		ScriptingTest_RemoveToolMenu(BlankMenuName);
	};
	TestTrue(TEXT("A whitespace name gets the default name"), Blank.DisplayName.ToString().StartsWith(TEXT("Custom Marking Menu"), ESearchCase::CaseSensitive));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusScriptingNoChangeTest, "Editor.MarkingMenus.Scripting.NoChangeRecordsNoUndoStep", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusScriptingNoChangeTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::ScriptingTests;

	FScopedMarkingMenuSettingsSandbox Sandbox;
	if (!Sandbox.IsValid())
	{
		AddWarning(TEXT("GEditor is not available; skipping the scripting test."));
		return true;
	}
	FScriptingTestFixture Fixture;
	UMarkingMenusEditorSubsystem* Subsystem = Fixture.GetSubsystem(*this);
	if (Subsystem == nullptr)
	{
		return false;
	}

	const FMarkingMenuScriptingMenuInfo Custom = Subsystem->CreateCustomMenu(FText::FromString(TEXT("Same")), PlaceName);
	const FName CustomName = Custom.MenuName;
	ON_SCOPE_EXIT
	{
		ScriptingTest_RemoveToolMenu(CustomName);
	};

	FScriptingTestBroadcastCounter Counter;
	const int32 UndoCountBefore = Sandbox.GetUndoCount();

	const FMarkingMenuScriptingMenuInfo Enabled = Subsystem->SetMenuEnabled(RootMenuName, true);
	TestTrue(TEXT("The menu is on"), Enabled.bEnabled);
	TestEqual(TEXT("Enabling an enabled menu records no undo step"), Sandbox.GetUndoCount(), UndoCountBefore);
	TestEqual(TEXT("Enabling an enabled menu broadcasts nothing"), Counter.Count, 0);

	const FMarkingMenuScriptingMenuInfo Renamed = Subsystem->RenameCustomMenu(CustomName, Custom.DisplayName);
	TestEqual(TEXT("The name is unchanged"), Renamed.DisplayName.ToString(), Custom.DisplayName.ToString());
	TestEqual(TEXT("Renaming to the same name records no undo step"), Sandbox.GetUndoCount(), UndoCountBefore);
	TestEqual(TEXT("Renaming to the same name broadcasts nothing"), Counter.Count, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusScriptingRevertToDefaultsTest, "Editor.MarkingMenus.Scripting.RevertToDefaults", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusScriptingRevertToDefaultsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::ScriptingTests;

	FScopedMarkingMenuSettingsSandbox Sandbox;
	if (!Sandbox.IsValid())
	{
		AddWarning(TEXT("GEditor is not available; skipping the scripting test."));
		return true;
	}
	FScriptingTestFixture Fixture;
	UMarkingMenusEditorSubsystem* Subsystem = Fixture.GetSubsystem(*this);
	if (Subsystem == nullptr)
	{
		return false;
	}

	EditUserSettings(LOCTEXT("RevertSetupStep", "Marking Menus Test Setup"), [](UMarkingMenuUserSettings& InSettings)
	{
		InSettings.HoldDelaySeconds = 0.5f;
	});
	const FName CustomName = Subsystem->CreateCustomMenu(FText::GetEmpty(), PlaceName).MenuName;
	ON_SCOPE_EXIT
	{
		ScriptingTest_RemoveToolMenu(CustomName);
	};
	Subsystem->AddUserEntry(RootMenuName, ScriptingTest_MakePythonEntry());
	TestTrue(TEXT("The custom menu's trigger is registered"), ScriptingTest_HasTrigger(CustomName));

	FScriptingTestBroadcastCounter Counter;
	const int32 UndoCountBefore = Sandbox.GetUndoCount();
	Subsystem->RevertToDefaults();

	const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>();
	TestNotNull(TEXT("The settings exist"), Settings);
	if (Settings == nullptr)
	{
		return false;
	}
	TestTrue(TEXT("No menu customizations"), Settings->Menus.IsEmpty());
	TestTrue(TEXT("No trigger overrides"), Settings->Triggers.IsEmpty());
	TestTrue(TEXT("No custom menus"), Settings->CustomMenus.IsEmpty());
	TestEqual(TEXT("Hold delay"), Settings->HoldDelaySeconds, UMarkingMenuUserSettings::DefaultHoldDelaySeconds);
	TestEqual(TEXT("Dead zone"), Settings->DeadZone, UMarkingMenuUserSettings::DefaultDeadZone);
	TestEqual(TEXT("Selection radius"), Settings->SelectionRadius, UMarkingMenuUserSettings::DefaultSelectionRadius);
	TestEqual(TEXT("Reverting is one undo step"), Sandbox.GetUndoCount(), UndoCountBefore + 1);
	TestEqual(TEXT("One broadcast for RevertToDefaults"), Counter.Count, 1);
	TestFalse(TEXT("The custom menu's trigger is gone"), ScriptingTest_HasTrigger(CustomName));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusScriptingUndoRedoTest, "Editor.MarkingMenus.Scripting.UndoRedo", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusScriptingUndoRedoTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::ScriptingTests;

	FScopedMarkingMenuSettingsSandbox Sandbox;
	if (!Sandbox.IsValid() || GEditor == nullptr)
	{
		AddWarning(TEXT("GEditor is not available; skipping the scripting test."));
		return true;
	}
	FScriptingTestFixture Fixture;
	UMarkingMenusEditorSubsystem* Subsystem = Fixture.GetSubsystem(*this);
	if (Subsystem == nullptr)
	{
		return false;
	}

	FScriptingTestBroadcastCounter Counter;
	const FName EntryName = Subsystem->AddUserEntry(RootMenuName, ScriptingTest_MakePythonEntry()).Name;
	TestEqual(TEXT("The entry was added"), Subsystem->GetMenu(RootMenuName).UserEntries.Num(), 1);

	const int32 CountBeforeUndo = Counter.Count;
	GEditor->UndoTransaction();
	TestTrue(TEXT("Undo removes the entry"), Subsystem->GetMenu(RootMenuName).UserEntries.IsEmpty());
	TestTrue(TEXT("Undo tells an open panel to redraw"), Counter.Count > CountBeforeUndo);

	GEditor->RedoTransaction();
	const FMarkingMenuScriptingMenuInfo Redone = Subsystem->GetMenu(RootMenuName);
	TestEqual(TEXT("Redo brings the entry back"), Redone.UserEntries.Num(), 1);
	if (Redone.UserEntries.Num() == 1)
	{
		TestEqual(TEXT("The entry has its name"), Redone.UserEntries[0].Name, EntryName);
	}
	return true;
}

#undef LOCTEXT_NAMESPACE

#endif // WITH_DEV_AUTOMATION_TESTS
