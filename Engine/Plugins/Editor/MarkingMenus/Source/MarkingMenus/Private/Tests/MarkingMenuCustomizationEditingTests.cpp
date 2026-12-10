// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Customization/MarkingMenuCustomizationEditing.h"
#include "Framework/Commands/InputBindingManager.h"
#include "Framework/Commands/InputChord.h"
#include "Framework/Commands/UICommandInfo.h"
#include "InputCoreTypes.h"
#include "Internationalization/Text.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenuSettings.h"
#include "MarkingMenuTypes.h"
#include "Templates/SharedPointer.h"
#include "Tests/MarkingMenuTestUtils.h"
#include "UObject/NameTypes.h"
#include "UObject/UObjectGlobals.h"

namespace UE::MarkingMenus::Tests::CustomizationEditingTestHelpers
{
	/** NewObject copies the CDO's saved config, so the arrays are reset. */
	static UMarkingMenuUserSettings* MakeEditingSettings(FAutomationTestBase& InTest)
	{
		UMarkingMenuUserSettings* Settings = NewObject<UMarkingMenuUserSettings>();
		if (Settings == nullptr)
		{
			InTest.AddError(TEXT("NewObject returned null."));
			return nullptr;
		}
		Settings->Menus.Reset();
		Settings->CustomMenus.Reset();
		Settings->Triggers.Reset();
		return Settings;
	}

	static FMarkingMenuEntryOverride MakeEditingOverride(FName InEntryName, EMarkingMenuSlot InSlot, bool bInHidden = false)
	{
		FMarkingMenuEntryOverride Result;
		Result.EntryName = InEntryName;
		Result.Slot = InSlot;
		Result.bHidden = bInHidden;
		return Result;
	}

	static FMarkingMenuUserEntry MakeEditingUserEntry(FName InName, EMarkingMenuSlot InSlot, const FText& InLabel)
	{
		FMarkingMenuUserEntry Result;
		Result.Name = InName;
		Result.Slot = InSlot;
		Result.Label = InLabel;
		return Result;
	}

	static FMarkingMenuCustomization MakeEditingCustomization(FName InMenuName)
	{
		FMarkingMenuCustomization Result;
		Result.MenuName = InMenuName;
		return Result;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingPlaceEntryAddsOverrideTest, "Editor.MarkingMenus.Editing.PlaceEntryAddsOverride", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingPlaceEntryAddsOverrideTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests::CustomizationEditingTestHelpers;
	UMarkingMenuUserSettings* Settings = MakeEditingSettings(*this);
	if (Settings == nullptr)
	{
		return false;
	}

	Editing::PlaceEntry(*Settings, "M", "Up", EMarkingMenuSlot::E);

	TestEqual(TEXT("One customization"), Settings->Menus.Num(), 1);
	if (Settings->Menus.Num() != 1)
	{
		return false;
	}
	TestEqual(TEXT("Menu name"), Settings->Menus[0].MenuName, FName("M"));
	TestEqual(TEXT("One override"), Settings->Menus[0].Overrides.Num(), 1);
	if (Settings->Menus[0].Overrides.Num() != 1)
	{
		return false;
	}
	const FMarkingMenuEntryOverride& Override = Settings->Menus[0].Overrides[0];
	TestEqual(TEXT("Entry name"), Override.EntryName, FName("Up"));
	TestEqual(TEXT("Slot"), Override.Slot, EMarkingMenuSlot::E);
	TestFalse(TEXT("Not hidden"), Override.bHidden);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingPlaceEntryDisplacesPinnedClaimantTest, "Editor.MarkingMenus.Editing.PlaceEntryDisplacesPinnedClaimant", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingPlaceEntryDisplacesPinnedClaimantTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests::CustomizationEditingTestHelpers;
	UMarkingMenuUserSettings* Settings = MakeEditingSettings(*this);
	if (Settings == nullptr)
	{
		return false;
	}
	FMarkingMenuCustomization Seed = MakeEditingCustomization("M");
	Seed.Overrides.Add(MakeEditingOverride("A", EMarkingMenuSlot::N));
	Seed.UserEntries.Add(MakeEditingUserEntry("User.1", EMarkingMenuSlot::N, FText::GetEmpty()));
	Settings->Menus.Add(Seed);

	Editing::PlaceEntry(*Settings, "M", "B", EMarkingMenuSlot::N);

	if (Settings->Menus.Num() != 1 || Settings->Menus[0].Overrides.Num() != 2 || Settings->Menus[0].UserEntries.Num() != 1)
	{
		AddError(TEXT("Unexpected customization shape."));
		return false;
	}
	const FMarkingMenuCustomization& Result = Settings->Menus[0];
	TestEqual(TEXT("A moved to Overflow"), Result.Overrides[0].Slot, EMarkingMenuSlot::Overflow);
	TestEqual(TEXT("B added"), Result.Overrides[1].EntryName, FName("B"));
	TestEqual(TEXT("B at N"), Result.Overrides[1].Slot, EMarkingMenuSlot::N);
	TestEqual(TEXT("User.1 moved to Overflow"), Result.UserEntries[0].Slot, EMarkingMenuSlot::Overflow);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingPlaceEntryAtOverflowDisplacesNothingTest, "Editor.MarkingMenus.Editing.PlaceEntryAtOverflowDisplacesNothing", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingPlaceEntryAtOverflowDisplacesNothingTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests::CustomizationEditingTestHelpers;
	UMarkingMenuUserSettings* Settings = MakeEditingSettings(*this);
	if (Settings == nullptr)
	{
		return false;
	}
	FMarkingMenuCustomization Seed = MakeEditingCustomization("M");
	Seed.Overrides.Add(MakeEditingOverride("A", EMarkingMenuSlot::N));
	Settings->Menus.Add(Seed);

	Editing::PlaceEntry(*Settings, "M", "B", EMarkingMenuSlot::Overflow);

	if (Settings->Menus.Num() != 1 || Settings->Menus[0].Overrides.Num() != 2)
	{
		AddError(TEXT("Unexpected customization shape."));
		return false;
	}
	TestEqual(TEXT("A stays at N"), Settings->Menus[0].Overrides[0].Slot, EMarkingMenuSlot::N);
	TestEqual(TEXT("B at Overflow"), Settings->Menus[0].Overrides[1].Slot, EMarkingMenuSlot::Overflow);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingPlaceEntryUnhidesTest, "Editor.MarkingMenus.Editing.PlaceEntryUnhides", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingPlaceEntryUnhidesTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests::CustomizationEditingTestHelpers;
	UMarkingMenuUserSettings* Settings = MakeEditingSettings(*this);
	if (Settings == nullptr)
	{
		return false;
	}

	Editing::HideEntry(*Settings, "M", "Up");
	Editing::PlaceEntry(*Settings, "M", "Up", EMarkingMenuSlot::S);

	if (Settings->Menus.Num() != 1 || Settings->Menus[0].Overrides.Num() != 1)
	{
		AddError(TEXT("Unexpected customization shape."));
		return false;
	}
	const FMarkingMenuEntryOverride& Override = Settings->Menus[0].Overrides[0];
	TestEqual(TEXT("Entry name"), Override.EntryName, FName("Up"));
	TestEqual(TEXT("Slot"), Override.Slot, EMarkingMenuSlot::S);
	TestFalse(TEXT("Not hidden"), Override.bHidden);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingHideAndResetEntryTest, "Editor.MarkingMenus.Editing.HideAndResetEntry", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingHideAndResetEntryTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests::CustomizationEditingTestHelpers;
	UMarkingMenuUserSettings* Settings = MakeEditingSettings(*this);
	if (Settings == nullptr)
	{
		return false;
	}

	Editing::HideEntry(*Settings, "M", "Up");
	if (Settings->Menus.Num() != 1 || Settings->Menus[0].Overrides.Num() != 1)
	{
		AddError(TEXT("Unexpected customization shape."));
		return false;
	}
	TestTrue(TEXT("Hidden"), Settings->Menus[0].Overrides[0].bHidden);

	Editing::ResetEntry(*Settings, "M", "Up");
	TestEqual(TEXT("Customization removed"), Settings->Menus.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingAddUserEntryNamesUniquelyTest, "Editor.MarkingMenus.Editing.AddUserEntryNamesUniquely", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingAddUserEntryNamesUniquelyTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests::CustomizationEditingTestHelpers;
	UMarkingMenuUserSettings* Settings = MakeEditingSettings(*this);
	if (Settings == nullptr)
	{
		return false;
	}

	const FName First = Editing::AddUserEntry(*Settings, "M", FMarkingMenuUserEntry());
	const FName Second = Editing::AddUserEntry(*Settings, "M", FMarkingMenuUserEntry());
	TestEqual(TEXT("First"), First, FName("User.1"));
	TestEqual(TEXT("Second"), Second, FName("User.2"));

	Editing::RemoveUserEntry(*Settings, "M", First);
	const FName Third = Editing::AddUserEntry(*Settings, "M", FMarkingMenuUserEntry());
	TestEqual(TEXT("Freed name is reused"), Third, FName("User.1"));
	if (Settings->Menus.Num() != 1)
	{
		AddError(TEXT("Expected one customization."));
		return false;
	}
	TestEqual(TEXT("Two user entries"), Settings->Menus[0].UserEntries.Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingUpdateAndPlaceUserEntryTest, "Editor.MarkingMenus.Editing.UpdateAndPlaceUserEntry", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingUpdateAndPlaceUserEntryTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests::CustomizationEditingTestHelpers;
	UMarkingMenuUserSettings* Settings = MakeEditingSettings(*this);
	if (Settings == nullptr)
	{
		return false;
	}

	const FName Name = Editing::AddUserEntry(*Settings, "M", MakeEditingUserEntry(NAME_None, EMarkingMenuSlot::Overflow, FText::FromString(TEXT("Old"))));
	Editing::UpdateUserEntry(*Settings, "M", MakeEditingUserEntry(Name, EMarkingMenuSlot::Overflow, FText::FromString(TEXT("New"))));
	if (Settings->Menus.Num() != 1 || Settings->Menus[0].UserEntries.Num() != 1)
	{
		AddError(TEXT("Unexpected customization shape."));
		return false;
	}
	TestEqual(TEXT("Label updated"), Settings->Menus[0].UserEntries[0].Label.ToString(), FString(TEXT("New")));

	Settings->Menus[0].Overrides.Add(MakeEditingOverride("A", EMarkingMenuSlot::W));
	Editing::PlaceUserEntry(*Settings, "M", Name, EMarkingMenuSlot::W);
	TestEqual(TEXT("User entry at W"), Settings->Menus[0].UserEntries[0].Slot, EMarkingMenuSlot::W);
	TestEqual(TEXT("A displaced to Overflow"), Settings->Menus[0].Overrides[0].Slot, EMarkingMenuSlot::Overflow);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingResetMenuRemovesCustomizationTest, "Editor.MarkingMenus.Editing.ResetMenuRemovesCustomization", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingResetMenuRemovesCustomizationTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests::CustomizationEditingTestHelpers;
	UMarkingMenuUserSettings* Settings = MakeEditingSettings(*this);
	if (Settings == nullptr)
	{
		return false;
	}
	Settings->Menus.Add(MakeEditingCustomization("M"));
	Settings->Menus.Add(MakeEditingCustomization("Other"));
	Settings->Menus.Add(MakeEditingCustomization("M"));

	Editing::ResetMenu(*Settings, "M");

	TestEqual(TEXT("One customization left"), Settings->Menus.Num(), 1);
	if (Settings->Menus.Num() != 1)
	{
		return false;
	}
	TestEqual(TEXT("It is Other"), Settings->Menus[0].MenuName, FName("Other"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingEditsFirstCustomizationTest, "Editor.MarkingMenus.Editing.EditsFirstCustomization", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingEditsFirstCustomizationTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests::CustomizationEditingTestHelpers;
	UMarkingMenuUserSettings* Settings = MakeEditingSettings(*this);
	if (Settings == nullptr)
	{
		return false;
	}
	Settings->Menus.Add(MakeEditingCustomization("M"));
	Settings->Menus.Add(MakeEditingCustomization("M"));

	Editing::PlaceEntry(*Settings, "M", "Up", EMarkingMenuSlot::E);

	if (Settings->Menus.Num() != 2)
	{
		AddError(TEXT("Expected two customizations."));
		return false;
	}
	TestEqual(TEXT("First edited"), Settings->Menus[0].Overrides.Num(), 1);
	TestEqual(TEXT("Second untouched"), Settings->Menus[1].Overrides.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingTriggerOverridesStayTidyTest, "Editor.MarkingMenus.Editing.TriggerOverridesStayTidy", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingTriggerOverridesStayTidyTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests::CustomizationEditingTestHelpers;
	UMarkingMenuUserSettings* Settings = MakeEditingSettings(*this);
	if (Settings == nullptr)
	{
		return false;
	}

	Editing::SetTriggerEnabled(*Settings, "T", false);
	if (Settings->Triggers.Num() != 1)
	{
		AddError(TEXT("Disabling should add an override."));
		return false;
	}
	TestFalse(TEXT("Disabled"), Settings->Triggers[0].bEnabled);

	Editing::SetTriggerInput(*Settings, "T", FInputChord(EKeys::F), EKeys::RightMouseButton);
	if (Settings->Triggers.Num() != 1)
	{
		AddError(TEXT("Setting input should reuse the override."));
		return false;
	}
	TestTrue(TEXT("Input overridden"), Settings->Triggers[0].bOverrideInput);
	TestTrue(TEXT("Chord is F"), Settings->Triggers[0].Chord == FInputChord(EKeys::F));
	TestTrue(TEXT("Button is RMB"), Settings->Triggers[0].MouseButton == EKeys::RightMouseButton);

	Editing::ResetTriggerInput(*Settings, "T");
	if (Settings->Triggers.Num() != 1)
	{
		AddError(TEXT("The override is still disabled, so it must stay."));
		return false;
	}
	TestFalse(TEXT("Input override cleared"), Settings->Triggers[0].bOverrideInput);
	TestTrue(TEXT("Chord cleared"), Settings->Triggers[0].Chord == FInputChord());
	TestTrue(TEXT("Button cleared"), Settings->Triggers[0].MouseButton == EKeys::Invalid);

	Editing::SetTriggerEnabled(*Settings, "T", true);
	TestEqual(TEXT("Default override removed"), Settings->Triggers.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingEffectiveTriggerInputTest, "Editor.MarkingMenus.Editing.EffectiveTriggerInput", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingEffectiveTriggerInputTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests;
	FScopedTestCommands Commands;
	const TSharedPtr<FUICommandInfo> TriggerCommand = FMarkingMenuTestCommands::Get().Trigger;
	if (!TriggerCommand.IsValid())
	{
		AddError(TEXT("Trigger command is not registered."));
		return false;
	}

	FMarkingMenuTrigger Trigger;
	Trigger.Name = "T";
	Trigger.Command = TriggerCommand;
	Trigger.MouseButton = EKeys::LeftMouseButton;

	const Editing::FMarkingMenuTriggerInput Default = Editing::GetEffectiveTriggerInput(Trigger, nullptr);
	TestTrue(TEXT("Default chord is Space"), Default.Chord == FInputChord(EKeys::SpaceBar));
	TestTrue(TEXT("Default button is LMB"), Default.MouseButton == EKeys::LeftMouseButton);
	TestFalse(TEXT("Default is not an override"), Default.bIsOverride);
	const FString ExpectedDefaultText = FInputChord(EKeys::SpaceBar).GetInputText().ToString() + TEXT(" + ") + EKeys::LeftMouseButton.GetDisplayName().ToString();
	TestEqual(TEXT("Default text"), Editing::GetTriggerInputText(Default).ToString(), ExpectedDefaultText);

	FMarkingMenuTriggerOverride Override;
	Override.TriggerName = "T";
	Override.bOverrideInput = true;
	Override.Chord = FInputChord(EKeys::F);
	Override.MouseButton = EKeys::Invalid;
	const Editing::FMarkingMenuTriggerInput Overridden = Editing::GetEffectiveTriggerInput(Trigger, &Override);
	TestTrue(TEXT("Override chord is F"), Overridden.Chord == FInputChord(EKeys::F));
	TestTrue(TEXT("Override button is Invalid"), Overridden.MouseButton == EKeys::Invalid);
	TestTrue(TEXT("Override flagged"), Overridden.bIsOverride);
	TestEqual(TEXT("Override text"), Editing::GetTriggerInputText(Overridden).ToString(), FInputChord(EKeys::F).GetInputText().ToString());

	FMarkingMenuTriggerOverride MouseOnlyOverride;
	MouseOnlyOverride.TriggerName = "T";
	MouseOnlyOverride.bOverrideInput = true;
	MouseOnlyOverride.Chord = FInputChord();
	MouseOnlyOverride.MouseButton = EKeys::LeftMouseButton;
	const Editing::FMarkingMenuTriggerInput NoKey = Editing::GetEffectiveTriggerInput(Trigger, &MouseOnlyOverride);
	TestEqual(TEXT("No key text"), Editing::GetTriggerInputText(NoKey).ToString(), FString(TEXT("No key (won't open)")));

	Editing::FMarkingMenuTriggerInput KeyOnlyNoKey;
	TestEqual(TEXT("Key-only without a chord"), Editing::GetTriggerInputText(KeyOnlyNoKey).ToString(), FString(TEXT("No key (won't open)")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingAddUserEntryDisplacesPinnedClaimantTest, "Editor.MarkingMenus.Editing.AddUserEntryDisplacesPinnedClaimant", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingAddUserEntryDisplacesPinnedClaimantTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests::CustomizationEditingTestHelpers;
	UMarkingMenuUserSettings* Settings = MakeEditingSettings(*this);
	if (Settings == nullptr)
	{
		return false;
	}
	FMarkingMenuCustomization Seed = MakeEditingCustomization("M");
	Seed.Overrides.Add(MakeEditingOverride("A", EMarkingMenuSlot::W));
	Settings->Menus.Add(Seed);

	const FName Name = Editing::AddUserEntry(*Settings, "M", MakeEditingUserEntry(NAME_None, EMarkingMenuSlot::W, FText::GetEmpty()));

	if (Settings->Menus.Num() != 1 || Settings->Menus[0].Overrides.Num() != 1 || Settings->Menus[0].UserEntries.Num() != 1)
	{
		AddError(TEXT("Unexpected customization shape."));
		return false;
	}
	TestEqual(TEXT("A displaced to Overflow"), Settings->Menus[0].Overrides[0].Slot, EMarkingMenuSlot::Overflow);
	TestEqual(TEXT("New entry name"), Settings->Menus[0].UserEntries[0].Name, Name);
	TestEqual(TEXT("New entry at W"), Settings->Menus[0].UserEntries[0].Slot, EMarkingMenuSlot::W);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingAddUserEntryAtOverflowDisplacesNothingTest, "Editor.MarkingMenus.Editing.AddUserEntryAtOverflowDisplacesNothing", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingAddUserEntryAtOverflowDisplacesNothingTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests::CustomizationEditingTestHelpers;
	UMarkingMenuUserSettings* Settings = MakeEditingSettings(*this);
	if (Settings == nullptr)
	{
		return false;
	}
	// The panel's Add to Overflow row adds this way when every direction is already taken.
	FMarkingMenuCustomization Seed = MakeEditingCustomization("M");
	Seed.Overrides.Add(MakeEditingOverride("A", EMarkingMenuSlot::N));
	Seed.UserEntries.Add(MakeEditingUserEntry("User.1", EMarkingMenuSlot::S, FText::GetEmpty()));
	Settings->Menus.Add(Seed);

	const FName Name = Editing::AddUserEntry(*Settings, "M", MakeEditingUserEntry(NAME_None, EMarkingMenuSlot::Overflow, FText::GetEmpty()));

	if (Settings->Menus.Num() != 1 || Settings->Menus[0].Overrides.Num() != 1 || Settings->Menus[0].UserEntries.Num() != 2)
	{
		AddError(TEXT("Unexpected customization shape."));
		return false;
	}
	TestEqual(TEXT("A stays at N"), Settings->Menus[0].Overrides[0].Slot, EMarkingMenuSlot::N);
	TestEqual(TEXT("User.1 stays at S"), Settings->Menus[0].UserEntries[0].Slot, EMarkingMenuSlot::S);
	TestEqual(TEXT("New entry name"), Settings->Menus[0].UserEntries[1].Name, Name);
	TestEqual(TEXT("New entry at Overflow"), Settings->Menus[0].UserEntries[1].Slot, EMarkingMenuSlot::Overflow);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingUpdateUserEntryKeepsSlotClaimantsTest, "Editor.MarkingMenus.Editing.UpdateUserEntryKeepsSlotClaimants", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingUpdateUserEntryKeepsSlotClaimantsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests::CustomizationEditingTestHelpers;
	UMarkingMenuUserSettings* Settings = MakeEditingSettings(*this);
	if (Settings == nullptr)
	{
		return false;
	}
	FMarkingMenuCustomization Seed = MakeEditingCustomization("M");
	Seed.Overrides.Add(MakeEditingOverride("A", EMarkingMenuSlot::W));
	Seed.UserEntries.Add(MakeEditingUserEntry("User.1", EMarkingMenuSlot::W, FText::FromString(TEXT("Old"))));
	Settings->Menus.Add(Seed);

	Editing::UpdateUserEntry(*Settings, "M", MakeEditingUserEntry("User.1", EMarkingMenuSlot::W, FText::FromString(TEXT("New"))));

	if (Settings->Menus.Num() != 1 || Settings->Menus[0].Overrides.Num() != 1 || Settings->Menus[0].UserEntries.Num() != 1)
	{
		AddError(TEXT("Unexpected customization shape."));
		return false;
	}
	TestEqual(TEXT("A still at W"), Settings->Menus[0].Overrides[0].Slot, EMarkingMenuSlot::W);
	TestEqual(TEXT("User.1 still at W"), Settings->Menus[0].UserEntries[0].Slot, EMarkingMenuSlot::W);
	TestEqual(TEXT("Label updated"), Settings->Menus[0].UserEntries[0].Label.ToString(), FString(TEXT("New")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingAddCustomMenuNamesAndIdsTest, "Editor.MarkingMenus.Editing.AddCustomMenuNamesAndIds", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingAddCustomMenuNamesAndIdsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests::CustomizationEditingTestHelpers;
	UMarkingMenuUserSettings* Settings = MakeEditingSettings(*this);
	if (Settings == nullptr)
	{
		return false;
	}

	const FName First = Editing::AddCustomMenu(*Settings, "LevelViewport");
	const FName Second = Editing::AddCustomMenu(*Settings, "LevelViewport");
	const FName Third = Editing::AddCustomMenu(*Settings, "LevelViewport");
	TestEqual(TEXT("First id"), First, FName("MarkingMenus.Custom.1"));
	TestEqual(TEXT("Second id"), Second, FName("MarkingMenus.Custom.2"));
	TestEqual(TEXT("Third id"), Third, FName("MarkingMenus.Custom.3"));
	if (Settings->CustomMenus.Num() != 3)
	{
		AddError(TEXT("Expected three custom menus."));
		return false;
	}
	TestEqual(TEXT("First name"), Settings->CustomMenus[0].DisplayName.ToString(), FString(TEXT("Custom Marking Menu")));
	TestEqual(TEXT("Second name"), Settings->CustomMenus[1].DisplayName.ToString(), FString(TEXT("Custom Marking Menu (2)")));
	TestEqual(TEXT("Third name"), Settings->CustomMenus[2].DisplayName.ToString(), FString(TEXT("Custom Marking Menu (3)")));
	TestEqual(TEXT("Provider is stored"), Settings->CustomMenus[1].ProviderName, FName("LevelViewport"));

	Editing::DeleteCustomMenu(*Settings, Second);
	const FName Refilled = Editing::AddCustomMenu(*Settings, "LevelViewport");
	TestEqual(TEXT("The freed id is reused"), Refilled, FName("MarkingMenus.Custom.2"));
	const FMarkingMenuCustomMenu* RefilledMenu = Settings->FindCustomMenu(Refilled);
	if (RefilledMenu == nullptr)
	{
		AddError(TEXT("The re-added menu is missing."));
		return false;
	}
	TestEqual(TEXT("The freed name is reused"), RefilledMenu->DisplayName.ToString(), FString(TEXT("Custom Marking Menu (2)")));

	TestTrue(TEXT("A case-only rename is stored"), Editing::RenameCustomMenu(*Settings, First, FText::FromString(TEXT("custom marking menu"))));
	const FName Fourth = Editing::AddCustomMenu(*Settings, "LevelViewport");
	TestEqual(TEXT("Fourth id"), Fourth, FName("MarkingMenus.Custom.4"));
	const FMarkingMenuCustomMenu* FourthMenu = Settings->FindCustomMenu(Fourth);
	if (FourthMenu == nullptr)
	{
		AddError(TEXT("The fourth menu is missing."));
		return false;
	}
	TestEqual(TEXT("Names compare case-insensitively"), FourthMenu->DisplayName.ToString(), FString(TEXT("Custom Marking Menu (4)")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingRenameCustomMenuTest, "Editor.MarkingMenus.Editing.RenameCustomMenu", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingRenameCustomMenuTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests::CustomizationEditingTestHelpers;
	UMarkingMenuUserSettings* Settings = MakeEditingSettings(*this);
	if (Settings == nullptr)
	{
		return false;
	}
	const FName MenuName = Editing::AddCustomMenu(*Settings, "LevelViewport");
	if (Settings->CustomMenus.Num() != 1)
	{
		AddError(TEXT("Expected one custom menu."));
		return false;
	}

	TestTrue(TEXT("A new name can be renamed"), Editing::CanRenameCustomMenu(*Settings, MenuName, FText::FromString(TEXT("Anim"))));
	TestTrue(TEXT("A new name is accepted"), Editing::RenameCustomMenu(*Settings, MenuName, FText::FromString(TEXT("Anim"))));
	TestEqual(TEXT("It is stored"), Settings->CustomMenus[0].DisplayName.ToString(), FString(TEXT("Anim")));
	TestFalse(TEXT("A blank name cannot be renamed"), Editing::CanRenameCustomMenu(*Settings, MenuName, FText::FromString(TEXT("   "))));
	TestFalse(TEXT("A blank name is rejected"), Editing::RenameCustomMenu(*Settings, MenuName, FText::FromString(TEXT("   "))));
	TestEqual(TEXT("The name is unchanged"), Settings->CustomMenus[0].DisplayName.ToString(), FString(TEXT("Anim")));
	TestFalse(TEXT("The same name cannot be renamed"), Editing::CanRenameCustomMenu(*Settings, MenuName, FText::FromString(TEXT("Anim"))));
	TestFalse(TEXT("The same name is rejected"), Editing::RenameCustomMenu(*Settings, MenuName, FText::FromString(TEXT("Anim"))));
	TestFalse(TEXT("An unknown menu cannot be renamed"), Editing::CanRenameCustomMenu(*Settings, "MarkingMenus.Custom.99", FText::FromString(TEXT("Other"))));
	TestFalse(TEXT("An unknown menu is rejected"), Editing::RenameCustomMenu(*Settings, "MarkingMenus.Custom.99", FText::FromString(TEXT("Other"))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingSetCustomMenuProviderTest, "Editor.MarkingMenus.Editing.SetCustomMenuProvider", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingSetCustomMenuProviderTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests::CustomizationEditingTestHelpers;
	UMarkingMenuUserSettings* Settings = MakeEditingSettings(*this);
	if (Settings == nullptr)
	{
		return false;
	}
	const FName First = Editing::AddCustomMenu(*Settings, "LevelViewport");
	Editing::AddCustomMenu(*Settings, "LevelViewport");
	if (Settings->CustomMenus.Num() != 2)
	{
		AddError(TEXT("Expected two custom menus."));
		return false;
	}

	Editing::SetCustomMenuProvider(*Settings, First, "Sequencer");

	TestEqual(TEXT("The menu changed provider"), Settings->CustomMenus[0].ProviderName, FName("Sequencer"));
	TestEqual(TEXT("The other menu did not"), Settings->CustomMenus[1].ProviderName, FName("LevelViewport"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingDeleteCustomMenuRemovesReferencesTest, "Editor.MarkingMenus.Editing.DeleteCustomMenuRemovesReferences", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingDeleteCustomMenuRemovesReferencesTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests::CustomizationEditingTestHelpers;
	UMarkingMenuUserSettings* Settings = MakeEditingSettings(*this);
	if (Settings == nullptr)
	{
		return false;
	}
	const FName Deleted = Editing::AddCustomMenu(*Settings, "LevelViewport");
	const FName Kept = Editing::AddCustomMenu(*Settings, "LevelViewport");

	FMarkingMenuCustomization DeletedCustomization = MakeEditingCustomization(Deleted);
	DeletedCustomization.UserEntries.Add(MakeEditingUserEntry("User.1", EMarkingMenuSlot::N, FText::FromString(TEXT("Own"))));
	Settings->Menus.Add(DeletedCustomization);

	FMarkingMenuTriggerOverride TriggerOverride;
	TriggerOverride.TriggerName = Deleted;
	TriggerOverride.bEnabled = false;
	Settings->Triggers.Add(TriggerOverride);

	FMarkingMenuUserEntry LinkToDeleted = MakeEditingUserEntry("User.1", EMarkingMenuSlot::E, FText::FromString(TEXT("Link")));
	LinkToDeleted.ActionType = EMarkingMenuUserActionType::Menu;
	LinkToDeleted.SubMenu = Deleted;
	FMarkingMenuUserEntry CommandEntry = MakeEditingUserEntry("User.2", EMarkingMenuSlot::W, FText::FromString(TEXT("Command")));
	FMarkingMenuCustomization BuiltInCustomization = MakeEditingCustomization("MarkingMenusTest.BuiltIn");
	BuiltInCustomization.UserEntries.Add(LinkToDeleted);
	BuiltInCustomization.UserEntries.Add(CommandEntry);
	Settings->Menus.Add(BuiltInCustomization);

	FMarkingMenuCustomization KeptCustomization = MakeEditingCustomization(Kept);
	KeptCustomization.UserEntries.Add(LinkToDeleted);
	Settings->Menus.Add(KeptCustomization);

	Editing::DeleteCustomMenu(*Settings, Deleted);

	TestEqual(TEXT("One custom menu remains"), Settings->CustomMenus.Num(), 1);
	TestNotNull(TEXT("The other custom menu remains"), Settings->FindCustomMenu(Kept));
	TestNull(TEXT("The deleted menu is gone"), Settings->FindCustomMenu(Deleted));
	TestNull(TEXT("Its customization is gone"), Settings->FindMenuCustomization(Deleted));
	TestNull(TEXT("Its trigger override is gone"), Settings->FindTriggerOverride(Deleted));
	TestNull(TEXT("A customization left empty is removed"), Settings->FindMenuCustomization(Kept));

	const FMarkingMenuCustomization* BuiltIn = Settings->FindMenuCustomization("MarkingMenusTest.BuiltIn");
	if (BuiltIn == nullptr)
	{
		AddError(TEXT("The built-in customization was removed."));
		return false;
	}
	TestEqual(TEXT("Only the command entry remains"), BuiltIn->UserEntries.Num(), 1);
	if (BuiltIn->UserEntries.Num() == 1)
	{
		TestEqual(TEXT("It is the command entry"), BuiltIn->UserEntries[0].Name, FName("User.2"));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingDefaultCustomMenuProviderTest, "Editor.MarkingMenus.Editing.DefaultCustomMenuProvider", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingDefaultCustomMenuProviderTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	const TArray<FName> Both = {FName("Sequencer"), FName("LevelViewport")};
	const TArray<FName> OnlySequencer = {FName("Sequencer")};
	const TArray<FName> NoProviders;
	TestEqual(TEXT("LevelViewport is preferred"), Editing::GetDefaultCustomMenuProvider(Both), FName("LevelViewport"));
	TestEqual(TEXT("Otherwise the first"), Editing::GetDefaultCustomMenuProvider(OnlySequencer), FName("Sequencer"));
	TestEqual(TEXT("No providers gives None"), Editing::GetDefaultCustomMenuProvider(NoProviders), FName(NAME_None));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingMenuOptionsTest, "Editor.MarkingMenus.Editing.MenuOptions", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingMenuOptionsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	struct FMenuOptionsTestSpec
	{
		const TCHAR* Name;
		const TCHAR* MenuName;
		const TCHAR* DisplayName;
	};
	const FMenuOptionsTestSpec Specs[] = {
		{TEXT("T1"), TEXT("M.B"), TEXT("Bravo")},
		{TEXT("T2"), TEXT("M.A"), TEXT("Alpha")},
		{TEXT("T3"), TEXT("M.A"), TEXT("Other")},
		{TEXT("T4"), TEXT("M.C"), TEXT("")},
		{TEXT("T5"), TEXT("M.X"), TEXT("Excluded")},
	};
	TArray<FMarkingMenuTrigger> Triggers;
	for (const FMenuOptionsTestSpec& Spec : Specs)
	{
		FMarkingMenuTrigger& Trigger = Triggers.AddDefaulted_GetRef();
		Trigger.Name = FName(Spec.Name);
		Trigger.MenuName = FName(Spec.MenuName);
		Trigger.DisplayName = FText::FromString(Spec.DisplayName);
	}

	const TArray<Editing::FMarkingMenuMenuOption> Options = Editing::GetMenuOptions(Triggers, "M.X");

	if (Options.Num() != 3)
	{
		AddError(TEXT("Expected three options."));
		return false;
	}
	TestEqual(TEXT("First menu"), Options[0].MenuName, FName("M.A"));
	TestEqual(TEXT("The first trigger names the menu"), Options[0].DisplayName.ToString(), FString(TEXT("Alpha")));
	TestEqual(TEXT("Second menu"), Options[1].MenuName, FName("M.B"));
	TestEqual(TEXT("Second name"), Options[1].DisplayName.ToString(), FString(TEXT("Bravo")));
	TestEqual(TEXT("Third menu"), Options[2].MenuName, FName("M.C"));
	TestEqual(TEXT("An empty display name falls back to the trigger name"), Options[2].DisplayName.ToString(), FString(TEXT("T4")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingCommandOptionsIncludeTestCommandTest, "Editor.MarkingMenus.Editing.CommandOptionsIncludeTestCommand", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingCommandOptionsIncludeTestCommandTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests;
	FScopedTestCommands Commands;
	const TSharedPtr<FUICommandInfo> EntryCommand = FMarkingMenuTestCommands::Get().EntryCommand;
	if (!EntryCommand.IsValid())
	{
		AddError(TEXT("EntryCommand is not registered."));
		return false;
	}
	const TSharedPtr<FBindingContext> Context = FInputBindingManager::Get().GetContextByName(EntryCommand->GetBindingContext());
	if (!Context.IsValid())
	{
		AddError(TEXT("The test binding context is not registered."));
		return false;
	}

	const FName ExpectedValue("MarkingMenusTest.EntryCommand");
	const TArray<Editing::FMarkingMenuCommandOption> Options = Editing::GetCommandOptions();
	const Editing::FMarkingMenuCommandOption* Found = Options.FindByPredicate([ExpectedValue](const Editing::FMarkingMenuCommandOption& InOption)
	{
		return InOption.Value == ExpectedValue;
	});
	TestNotNull(TEXT("Option for the test command"), Found);
	if (Found == nullptr)
	{
		return false;
	}

	const FText Expected = FText::Format(FText::FromString(TEXT("{0}: {1} ({2})")), Context->GetContextDesc(), EntryCommand->GetLabel(), FText::FromName(ExpectedValue));
	TestEqual(TEXT("Display name"), Found->DisplayName.ToString(), Expected.ToString());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingCommandOptionsForContextsTest, "Editor.MarkingMenus.Editing.CommandOptionsForContexts", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingCommandOptionsForContextsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests;
	FScopedTestCommands Commands;

	const TArray<FName> ContextNames = { FName("MarkingMenusTest") };
	const TArray<Editing::FMarkingMenuCommandOption> Options = Editing::GetCommandOptions(ContextNames);
	const FName ExpectedValue("MarkingMenusTest.EntryCommand");
	TestTrue(TEXT("Contains the test command"), Options.ContainsByPredicate([ExpectedValue](const Editing::FMarkingMenuCommandOption& InOption)
	{
		return InOption.Value == ExpectedValue;
	}));
	TestFalse(TEXT("Contains nothing outside the context"), Options.ContainsByPredicate([](const Editing::FMarkingMenuCommandOption& InOption)
	{
		return !InOption.Value.ToString().StartsWith(TEXT("MarkingMenusTest."));
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingCommandOptionsForUnknownContextIsEmptyTest, "Editor.MarkingMenus.Editing.CommandOptionsForUnknownContextIsEmpty", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingCommandOptionsForUnknownContextIsEmptyTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	const TArray<FName> ContextNames = { FName("MarkingMenusTest.NoSuchContext") };
	TestTrue(TEXT("An unknown context contributes nothing"), Editing::GetCommandOptions(ContextNames).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuEditingRevertToDefaultsTest, "Editor.MarkingMenus.Editing.RevertToDefaults", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuEditingRevertToDefaultsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Tests::CustomizationEditingTestHelpers;
	UMarkingMenuUserSettings* Settings = MakeEditingSettings(*this);
	if (Settings == nullptr)
	{
		return false;
	}

	Editing::AddCustomMenu(*Settings, "MarkingMenusTest.Provider");
	Editing::PlaceEntry(*Settings, "M", "Up", EMarkingMenuSlot::E);
	Editing::SetTriggerEnabled(*Settings, "MarkingMenusTest.Trigger", false);
	Settings->HoldDelaySeconds = 0.5f;
	Settings->DeadZone = 20.0f;
	Settings->SelectionRadius = 50.0f;
	TestFalse(TEXT("The setup has custom menus"), Settings->CustomMenus.IsEmpty());
	TestFalse(TEXT("The setup has customizations"), Settings->Menus.IsEmpty());
	TestFalse(TEXT("The setup has trigger overrides"), Settings->Triggers.IsEmpty());

	Editing::RevertToDefaults(*Settings);

	TestTrue(TEXT("No custom menus"), Settings->CustomMenus.IsEmpty());
	TestTrue(TEXT("No customizations"), Settings->Menus.IsEmpty());
	TestTrue(TEXT("No trigger overrides"), Settings->Triggers.IsEmpty());
	TestEqual(TEXT("Hold delay is the default"), Settings->HoldDelaySeconds, UMarkingMenuUserSettings::DefaultHoldDelaySeconds);
	TestEqual(TEXT("Dead zone is the default"), Settings->DeadZone, UMarkingMenuUserSettings::DefaultDeadZone);
	TestEqual(TEXT("Selection radius is the default"), Settings->SelectionRadius, UMarkingMenuUserSettings::DefaultSelectionRadius);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
