// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Customization/MarkingMenuCustomizationEditing.h"
#include "Customization/MarkingMenuSettingsEdit.h"
#include "Delegates/Delegate.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "IMarkingMenusModule.h"
#include "Internationalization/Internationalization.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenuSettings.h"
#include "MarkingMenuTypes.h"
#include "Templates/Function.h"
#include "Tests/MarkingMenuTestUtils.h"
#include "ToolMenus.h"
#include "UObject/NameTypes.h"
#include "UObject/UObjectGlobals.h"

#define LOCTEXT_NAMESPACE "MarkingMenusSettingsTests"

namespace UE::MarkingMenus::Tests::SettingsTests
{
	static const FName HookMenuName(TEXT("MarkingMenusTest.Custom.Hook"));

	/** Counts OnUserSettingsChanged broadcasts for its lifetime. */
	struct FScopedSettingsChangedCounter
	{
		FScopedSettingsChangedCounter()
			: Handle(UE::MarkingMenus::Private::OnUserSettingsChanged().AddLambda([this]()
			{
				++Count;
			}))
		{
		}

		~FScopedSettingsChangedCounter()
		{
			UE::MarkingMenus::Private::OnUserSettingsChanged().Remove(Handle);
		}

		FScopedSettingsChangedCounter(const FScopedSettingsChangedCounter&) = delete;
		FScopedSettingsChangedCounter& operator=(const FScopedSettingsChangedCounter&) = delete;

		int32 Count = 0;

	private:
		FDelegateHandle Handle;
	};

	static bool SettingsTestsHasTrigger(FName InName)
	{
		return IMarkingMenusModule::Get().GetTriggers().ContainsByPredicate([InName](const FMarkingMenuTrigger& InTrigger)
		{
			return InTrigger.Name == InName;
		});
	}

	/** Drops the empty ToolMenus menu a sync registers for a custom menu id. */
	static void SettingsTestsRemoveMenu(FName InMenuName)
	{
		if (UToolMenus* ToolMenus = UToolMenus::TryGet())
		{
			ToolMenus->RemoveMenu(InMenuName);
		}
	}

	/** Adds a custom menu to the settings CDO as one undo step and returns its id. Only valid inside a sandbox. */
	static FName SettingsTestsAddCustomMenu()
	{
		FName MenuName;
		UE::MarkingMenus::Private::EditUserSettings(LOCTEXT("AddCustomMenuStep", "Add Custom Marking Menu"), [&MenuName](UMarkingMenuUserSettings& InSettings)
		{
			MenuName = UE::MarkingMenus::Private::Editing::AddCustomMenu(InSettings, NAME_None);
		});
		return MenuName;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSettingsFindsCustomizationAndTriggerStateTest, "Editor.MarkingMenus.Settings.FindsCustomizationAndTriggerState", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSettingsFindsCustomizationAndTriggerStateTest::RunTest(const FString& Parameters)
{
	UMarkingMenuUserSettings* Settings = NewObject<UMarkingMenuUserSettings>();
	if (Settings == nullptr)
	{
		AddError(TEXT("NewObject returned null."));
		return false;
	}

	// NewObject copies the CDO's arrays, which hold the user's saved config.
	Settings->Menus.Reset();
	Settings->CustomMenus.Reset();
	Settings->Triggers.Reset();

	FMarkingMenuEntryOverride Override;
	Override.EntryName = "Up";

	FMarkingMenuCustomization FirstCustomization;
	FirstCustomization.MenuName = "M";
	FirstCustomization.Overrides.Add(Override);
	FMarkingMenuCustomization SecondCustomization;
	SecondCustomization.MenuName = "M";
	Settings->Menus.Add(FirstCustomization);
	Settings->Menus.Add(SecondCustomization);

	const FMarkingMenuCustomization* Found = Settings->FindMenuCustomization("M");
	if (TestNotNull(TEXT("M is found"), Found))
	{
		if (Found == nullptr)
		{
			return false;
		}
		TestEqual(TEXT("The first match is returned"), Found->Overrides.Num(), 1);
		TestTrue(TEXT("It is the first array element"), Found == &Settings->Menus[0]);
	}
	TestNull(TEXT("An unknown menu finds nothing"), Settings->FindMenuCustomization("Unknown"));

	FMarkingMenuTriggerOverride DisabledOverride;
	DisabledOverride.TriggerName = "T";
	DisabledOverride.bEnabled = false;
	FMarkingMenuTriggerOverride EnabledOverride;
	EnabledOverride.TriggerName = "T";
	EnabledOverride.bEnabled = true;
	Settings->Triggers.Add(DisabledOverride);
	Settings->Triggers.Add(EnabledOverride);

	const FMarkingMenuTriggerOverride* FoundOverride = Settings->FindTriggerOverride("T");
	if (TestNotNull(TEXT("T has an override"), FoundOverride))
	{
		if (FoundOverride == nullptr)
		{
			return false;
		}
		TestFalse(TEXT("The first override for T wins"), FoundOverride->bEnabled);
	}
	TestNull(TEXT("An unknown trigger has no override"), Settings->FindTriggerOverride("Unknown"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSettingsFindCustomMenuTest, "Editor.MarkingMenus.Settings.FindCustomMenu", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSettingsFindCustomMenuTest::RunTest(const FString& Parameters)
{
	UMarkingMenuUserSettings* Settings = NewObject<UMarkingMenuUserSettings>();
	if (Settings == nullptr)
	{
		AddError(TEXT("NewObject returned null."));
		return false;
	}
	Settings->CustomMenus.Reset();

	FMarkingMenuCustomMenu FirstMenu;
	FirstMenu.MenuName = "MarkingMenusTest.Custom";
	FirstMenu.ProviderName = "First";
	FMarkingMenuCustomMenu SecondMenu;
	SecondMenu.MenuName = "MarkingMenusTest.Custom";
	SecondMenu.ProviderName = "Second";
	Settings->CustomMenus.Add(FirstMenu);
	Settings->CustomMenus.Add(SecondMenu);

	const FMarkingMenuCustomMenu* Found = Settings->FindCustomMenu("MarkingMenusTest.Custom");
	if (TestNotNull(TEXT("The menu is found"), Found))
	{
		if (Found == nullptr)
		{
			return false;
		}
		TestTrue(TEXT("It is the first array element"), Found == &Settings->CustomMenus[0]);
	}
	TestNull(TEXT("An unknown menu finds nothing"), Settings->FindCustomMenu("Unknown"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSettingsEditUserSettingsRecordsOneStepTest, "Editor.MarkingMenus.Settings.EditUserSettingsRecordsOneStep", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSettingsEditUserSettingsRecordsOneStepTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::SettingsTests;

	FScopedMarkingMenuSettingsSandbox Sandbox;
	if (!Sandbox.IsValid())
	{
		AddWarning(TEXT("GEditor is not available; skipping the edit test."));
		return true;
	}
	FScopedSettingsChangedCounter Counter;

	const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>();
	if (Settings == nullptr)
	{
		AddError(TEXT("The settings CDO is not available."));
		return false;
	}

	const int32 UndoCountBefore = Sandbox.GetUndoCount();
	FName MenuName;
	const bool bChanged = EditUserSettings(LOCTEXT("EditStep", "Add Custom Marking Menu"), [&MenuName](UMarkingMenuUserSettings& InSettings)
	{
		MenuName = Editing::AddCustomMenu(InSettings, NAME_None);
	});

	TestTrue(TEXT("The edit reports a change"), bChanged);
	TestFalse(TEXT("The edit returned an id"), MenuName.IsNone());
	TestNotNull(TEXT("The CDO has the new menu"), Settings->FindCustomMenu(MenuName));
	TestTrue(TEXT("The menu's trigger is registered"), SettingsTestsHasTrigger(MenuName));
	TestEqual(TEXT("The edit is one undo step"), Sandbox.GetUndoCount(), UndoCountBefore + 1);
	TestEqual(TEXT("The edit does not broadcast"), Counter.Count, 0);
	SettingsTestsRemoveMenu(MenuName);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSettingsEditUserSettingsCaseOnlyChangeTest, "Editor.MarkingMenus.Settings.EditUserSettingsCaseOnlyChange", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSettingsEditUserSettingsCaseOnlyChangeTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests;

	FScopedMarkingMenuSettingsSandbox Sandbox;
	if (!Sandbox.IsValid())
	{
		AddWarning(TEXT("GEditor is not available; skipping the edit test."));
		return true;
	}

	const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>();
	if (Settings == nullptr)
	{
		AddError(TEXT("The settings CDO is not available."));
		return false;
	}

	const FName MenuName("MarkingMenusTest.CaseMenu");
	const TCHAR* LowerScript = TEXT("unreal.editorlevellibrary");
	const TCHAR* MixedScript = TEXT("unreal.EditorLevelLibrary");

	EditUserSettings(LOCTEXT("CaseAddStep", "Add Marking Menu Entry"), [MenuName, LowerScript](UMarkingMenuUserSettings& InSettings)
	{
		FMarkingMenuUserEntry Entry;
		Entry.ActionType = EMarkingMenuUserActionType::Python;
		Entry.Script = LowerScript;
		Editing::AddUserEntry(InSettings, MenuName, Entry);
	});

	const FMarkingMenuCustomization* Customization = Settings->FindMenuCustomization(MenuName);
	TestNotNull(TEXT("The entry was added"), Customization);
	if (Customization == nullptr || Customization->UserEntries.Num() != 1)
	{
		AddError(TEXT("The setup entry is missing."));
		return false;
	}
	const FMarkingMenuUserEntry ExistingEntry = Customization->UserEntries[0];

	const bool bChanged = EditUserSettings(LOCTEXT("CaseEditStep", "Edit Marking Menu Entry"), [MenuName, MixedScript, ExistingEntry](UMarkingMenuUserSettings& InSettings)
	{
		FMarkingMenuUserEntry Updated = ExistingEntry;
		Updated.Script = MixedScript;
		Editing::UpdateUserEntry(InSettings, MenuName, Updated);
	});
	TestTrue(TEXT("A case-only change is a change"), bChanged);

	Customization = Settings->FindMenuCustomization(MenuName);
	if (Customization == nullptr || Customization->UserEntries.Num() != 1)
	{
		AddError(TEXT("The entry is missing after the edit."));
		return false;
	}
	TestTrue(TEXT("The CDO holds the new case"), Customization->UserEntries[0].Script.Equals(MixedScript, ESearchCase::CaseSensitive));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSettingsEditUserSettingsNoChangeTest, "Editor.MarkingMenus.Settings.EditUserSettingsNoChange", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSettingsEditUserSettingsNoChangeTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests;

	FScopedMarkingMenuSettingsSandbox Sandbox;
	if (!Sandbox.IsValid())
	{
		AddWarning(TEXT("GEditor is not available; skipping the edit test."));
		return true;
	}

	const int32 UndoCountBefore = Sandbox.GetUndoCount();
	const bool bChanged = EditUserSettings(LOCTEXT("NoChangeStep", "Enable Marking Menu"), [](UMarkingMenuUserSettings& InSettings)
	{
		Editing::SetTriggerEnabled(InSettings, "MarkingMenusTest.NoOverride", true);
	});

	TestFalse(TEXT("An edit that changes nothing reports no change"), bChanged);
	TestEqual(TEXT("It records no undo step"), Sandbox.GetUndoCount(), UndoCountBefore);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSettingsPostEditChangePropertySyncsTest, "Editor.MarkingMenus.Settings.PostEditChangePropertySyncs", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSettingsPostEditChangePropertySyncsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::SettingsTests;

	FScopedSettingsChangedCounter Counter;
	{
		FScopedMarkingMenuSettingsSandbox Sandbox;
		if (!Sandbox.IsValid())
		{
			AddWarning(TEXT("GEditor is not available; skipping the hook test."));
			return true;
		}

		UMarkingMenuUserSettings* Settings = GetMutableDefault<UMarkingMenuUserSettings>();
		if (Settings == nullptr)
		{
			AddError(TEXT("The settings CDO is not available."));
			return false;
		}

		FMarkingMenuCustomMenu HookMenu;
		HookMenu.MenuName = HookMenuName;
		Settings->CustomMenus.Add(HookMenu);
		Settings->PostEditChange();

		TestTrue(TEXT("The CDO's trigger is registered"), SettingsTestsHasTrigger(HookMenuName));
		TestEqual(TEXT("The CDO broadcasts once"), Counter.Count, 1);

		UMarkingMenuUserSettings* OtherSettings = NewObject<UMarkingMenuUserSettings>();
		if (OtherSettings == nullptr)
		{
			AddError(TEXT("NewObject returned null."));
			return false;
		}
		OtherSettings->PostEditChange();
		TestEqual(TEXT("Another object does not broadcast"), Counter.Count, 1);
	}

	TestFalse(TEXT("The sandbox restore removes the trigger"), SettingsTestsHasTrigger(HookMenuName));
	SettingsTestsRemoveMenu(HookMenuName);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSettingsUndoThroughCDOTest, "Editor.MarkingMenus.Settings.UndoThroughCDO", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuSettingsUndoThroughCDOTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::SettingsTests;

	FScopedMarkingMenuSettingsSandbox Sandbox;
	if (!Sandbox.IsValid() || GEditor == nullptr)
	{
		AddWarning(TEXT("GEditor is not available; skipping the undo test."));
		return true;
	}
	FScopedSettingsChangedCounter Counter;

	const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>();
	if (Settings == nullptr)
	{
		AddError(TEXT("The settings CDO is not available."));
		return false;
	}

	const FName MenuName = SettingsTestsAddCustomMenu();
	TestNotNull(TEXT("The edit added the menu"), Settings->FindCustomMenu(MenuName));
	TestEqual(TEXT("The edit is one undo step"), Sandbox.GetUndoCount(), 1);

	TestTrue(TEXT("Undo succeeds"), GEditor->UndoTransaction());
	TestNull(TEXT("Undo removes the menu"), Settings->FindCustomMenu(MenuName));
	TestFalse(TEXT("Undo unregisters the trigger"), SettingsTestsHasTrigger(MenuName));
	TestEqual(TEXT("Undo broadcasts once"), Counter.Count, 1);

	TestTrue(TEXT("Redo succeeds"), GEditor->RedoTransaction());
	TestNotNull(TEXT("Redo restores the menu"), Settings->FindCustomMenu(MenuName));
	TestTrue(TEXT("Redo registers the trigger again"), SettingsTestsHasTrigger(MenuName));
	TestEqual(TEXT("Redo broadcasts again"), Counter.Count, 2);
	SettingsTestsRemoveMenu(MenuName);
	return true;
}

#undef LOCTEXT_NAMESPACE

#endif // WITH_DEV_AUTOMATION_TESTS
