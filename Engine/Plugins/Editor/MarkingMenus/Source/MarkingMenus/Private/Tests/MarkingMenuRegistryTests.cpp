// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Framework/Commands/InputChord.h"
#include "InputCoreTypes.h"
#include "MarkingMenuTypes.h"
#include "Registry/MarkingMenuRegistry.h"
#include "Tests/MarkingMenuTestUtils.h"

namespace UE::MarkingMenus::Tests::RegistryTestHelpers
{
	static TSharedRef<FTestContextProvider> MakeProvider(int32 InMatchIndex)
	{
		TSharedRef<FTestContextProvider> Provider = MakeShared<FTestContextProvider>();
		Provider->MatchIndex = InMatchIndex;
		return Provider;
	}

	static FMarkingMenuTrigger MakeTrigger(FName InName, FName InProviderName)
	{
		FMarkingMenuTrigger Trigger;
		Trigger.Name = InName;
		Trigger.ProviderName = InProviderName;
		Trigger.MenuName = TEXT("MarkingMenus.Test.Menu");
		Trigger.Command = FMarkingMenuTestCommands::Get().Trigger;
		return Trigger;
	}

	/** Name of the best trigger, or NAME_None when nothing matched. */
	static FName FindTriggerName(const FMarkingMenuRegistry& InRegistry, const FInputChord& InChord, const FKey& InMouseButton)
	{
		const FMarkingMenuInvocation Invocation{};
		const TOptional<FMarkingMenuTriggerMatch> Result = InRegistry.FindBestTrigger(InChord, InMouseButton, Invocation, [](FName) -> const FMarkingMenuTriggerOverride* { return nullptr; });
		return Result.IsSet() ? Result->Trigger.Name : NAME_None;
	}

	/** The best match with InOverrides applied (first override per trigger name), unset when nothing matched. */
	static TOptional<FMarkingMenuTriggerMatch> FindTriggerMatchWithOverrides(const FMarkingMenuRegistry& InRegistry, const FInputChord& InChord, const FKey& InMouseButton, const TArray<FMarkingMenuTriggerOverride>& InOverrides)
	{
		const FMarkingMenuInvocation Invocation{};
		return InRegistry.FindBestTrigger(InChord, InMouseButton, Invocation, [&InOverrides](FName InTriggerName) -> const FMarkingMenuTriggerOverride*
		{
			return InOverrides.FindByPredicate([InTriggerName](const FMarkingMenuTriggerOverride& InOverride)
			{
				return InOverride.TriggerName == InTriggerName;
			});
		});
	}

	/** Name of the best trigger with InOverrides applied, or NAME_None when nothing matched. */
	static FName FindTriggerNameWithOverrides(const FMarkingMenuRegistry& InRegistry, const FInputChord& InChord, const FKey& InMouseButton, const TArray<FMarkingMenuTriggerOverride>& InOverrides)
	{
		const TOptional<FMarkingMenuTriggerMatch> Result = FindTriggerMatchWithOverrides(InRegistry, InChord, InMouseButton, InOverrides);
		return Result.IsSet() ? Result->Trigger.Name : NAME_None;
	}

	/** As FindTriggerName, with the triggers in InDisabledNames disabled. */
	static FName FindTriggerNameWithDisabled(const FMarkingMenuRegistry& InRegistry, const FInputChord& InChord, const FKey& InMouseButton, const TSet<FName>& InDisabledNames)
	{
		TArray<FMarkingMenuTriggerOverride> Overrides;
		for (const FName DisabledName : InDisabledNames)
		{
			FMarkingMenuTriggerOverride& Override = Overrides.AddDefaulted_GetRef();
			Override.TriggerName = DisabledName;
			Override.bEnabled = false;
		}
		return FindTriggerNameWithOverrides(InRegistry, InChord, InMouseButton, Overrides);
	}

	static FMarkingMenuTriggerOverride MakeInputOverride(FName InTriggerName, const FInputChord& InChord, const FKey& InMouseButton)
	{
		FMarkingMenuTriggerOverride Override;
		Override.TriggerName = InTriggerName;
		Override.bEnabled = true;
		Override.bOverrideInput = true;
		Override.Chord = InChord;
		Override.MouseButton = InMouseButton;
		return Override;
	}
}

#define MARKING_MENU_REGISTRY_TEST(TestClass, CaseName) \
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(TestClass, "Editor.MarkingMenus.Registry." CaseName, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter) \
	bool TestClass::RunTest(const FString& Parameters)

MARKING_MENU_REGISTRY_TEST(FMarkingMenuRegistryMatchesChordTest, "MatchesChord")
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::RegistryTestHelpers;
	FScopedTestCommands Commands;
	FMarkingMenuRegistry Registry;
	Registry.RegisterContextProvider(TEXT("P"), MakeProvider(0), 0, TEXT("O"));
	Registry.RegisterTrigger(MakeTrigger(TEXT("T"), TEXT("P")), TEXT("O"));

	TestEqual(TEXT("Space finds T"), FindTriggerName(Registry, FInputChord(EKeys::SpaceBar), EKeys::Invalid), FName(TEXT("T")));
	return true;
}

MARKING_MENU_REGISTRY_TEST(FMarkingMenuRegistryRejectsInvalidChordTest, "RejectsInvalidChord")
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::RegistryTestHelpers;
	FScopedTestCommands Commands;
	FMarkingMenuRegistry Registry;
	Registry.RegisterContextProvider(TEXT("P"), MakeProvider(0), 0, TEXT("O"));
	Registry.RegisterTrigger(MakeTrigger(TEXT("T"), TEXT("P")), TEXT("O"));

	TestEqual(TEXT("Invalid chord finds nothing"), FindTriggerName(Registry, FInputChord(), EKeys::Invalid), FName(NAME_None));
	return true;
}

MARKING_MENU_REGISTRY_TEST(FMarkingMenuRegistryRejectsOtherChordTest, "RejectsOtherChord")
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::RegistryTestHelpers;
	FScopedTestCommands Commands;
	FMarkingMenuRegistry Registry;
	Registry.RegisterContextProvider(TEXT("P"), MakeProvider(0), 0, TEXT("O"));
	Registry.RegisterTrigger(MakeTrigger(TEXT("T"), TEXT("P")), TEXT("O"));

	TestEqual(TEXT("F9 finds nothing"), FindTriggerName(Registry, FInputChord(EKeys::F9), EKeys::Invalid), FName(NAME_None));
	return true;
}

MARKING_MENU_REGISTRY_TEST(FMarkingMenuRegistryRejectsModifierMismatchTest, "RejectsModifierMismatch")
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::RegistryTestHelpers;
	FScopedTestCommands Commands;
	FMarkingMenuRegistry Registry;
	Registry.RegisterContextProvider(TEXT("P"), MakeProvider(0), 0, TEXT("O"));
	Registry.RegisterTrigger(MakeTrigger(TEXT("T"), TEXT("P")), TEXT("O"));

	TestEqual(TEXT("Shift+Space finds nothing"), FindTriggerName(Registry, FInputChord(EModifierKey::Shift, EKeys::SpaceBar), EKeys::Invalid), FName(NAME_None));
	return true;
}

MARKING_MENU_REGISTRY_TEST(FMarkingMenuRegistryRejectsMouseButtonMismatchTest, "RejectsMouseButtonMismatch")
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::RegistryTestHelpers;
	FScopedTestCommands Commands;
	FMarkingMenuRegistry Registry;
	Registry.RegisterContextProvider(TEXT("P"), MakeProvider(0), 0, TEXT("O"));
	Registry.RegisterTrigger(MakeTrigger(TEXT("T"), TEXT("P")), TEXT("O"));

	TestEqual(TEXT("Right mouse finds nothing"), FindTriggerName(Registry, FInputChord(EKeys::SpaceBar), EKeys::RightMouseButton), FName(NAME_None));
	return true;
}

MARKING_MENU_REGISTRY_TEST(FMarkingMenuRegistryRejectsUnmatchedProviderTest, "RejectsUnmatchedProvider")
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::RegistryTestHelpers;
	FScopedTestCommands Commands;
	FMarkingMenuRegistry Registry;
	Registry.RegisterContextProvider(TEXT("P"), MakeProvider(INDEX_NONE), 0, TEXT("O"));
	Registry.RegisterTrigger(MakeTrigger(TEXT("T"), TEXT("P")), TEXT("O"));

	TestEqual(TEXT("INDEX_NONE match finds nothing"), FindTriggerName(Registry, FInputChord(EKeys::SpaceBar), EKeys::Invalid), FName(NAME_None));
	return true;
}

MARKING_MENU_REGISTRY_TEST(FMarkingMenuRegistryRejectsUnknownProviderTest, "RejectsUnknownProvider")
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::RegistryTestHelpers;
	FScopedTestCommands Commands;
	FMarkingMenuRegistry Registry;
	Registry.RegisterTrigger(MakeTrigger(TEXT("T"), TEXT("Missing")), TEXT("O"));

	TestEqual(TEXT("Unregistered provider finds nothing"), FindTriggerName(Registry, FInputChord(EKeys::SpaceBar), EKeys::Invalid), FName(NAME_None));
	return true;
}

MARKING_MENU_REGISTRY_TEST(FMarkingMenuRegistryDeeperMatchWinsTest, "DeeperMatchWins")
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::RegistryTestHelpers;
	FScopedTestCommands Commands;
	FMarkingMenuRegistry Registry;
	Registry.RegisterContextProvider(TEXT("A"), MakeProvider(2), 0, TEXT("O"));
	Registry.RegisterContextProvider(TEXT("B"), MakeProvider(5), 0, TEXT("O"));
	Registry.RegisterTrigger(MakeTrigger(TEXT("TA"), TEXT("A")), TEXT("O"));
	Registry.RegisterTrigger(MakeTrigger(TEXT("TB"), TEXT("B")), TEXT("O"));

	TestEqual(TEXT("Index 5 beats index 2"), FindTriggerName(Registry, FInputChord(EKeys::SpaceBar), EKeys::Invalid), FName(TEXT("TB")));
	return true;
}

MARKING_MENU_REGISTRY_TEST(FMarkingMenuRegistryPriorityBreaksTieTest, "PriorityBreaksTie")
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::RegistryTestHelpers;
	FScopedTestCommands Commands;
	FMarkingMenuRegistry Registry;
	// B is registered first so that registration order cannot explain an A win.
	Registry.RegisterContextProvider(TEXT("B"), MakeProvider(3), 0, TEXT("O"));
	Registry.RegisterContextProvider(TEXT("A"), MakeProvider(3), 10, TEXT("O"));
	Registry.RegisterTrigger(MakeTrigger(TEXT("TB"), TEXT("B")), TEXT("O"));
	Registry.RegisterTrigger(MakeTrigger(TEXT("TA"), TEXT("A")), TEXT("O"));

	TestEqual(TEXT("Priority 10 beats priority 0"), FindTriggerName(Registry, FInputChord(EKeys::SpaceBar), EKeys::Invalid), FName(TEXT("TA")));
	return true;
}

MARKING_MENU_REGISTRY_TEST(FMarkingMenuRegistryRegistrationOrderBreaksTieTest, "RegistrationOrderBreaksTie")
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::RegistryTestHelpers;
	FScopedTestCommands Commands;
	FMarkingMenuRegistry Registry;
	Registry.RegisterContextProvider(TEXT("A"), MakeProvider(3), 0, TEXT("O"));
	Registry.RegisterContextProvider(TEXT("B"), MakeProvider(3), 0, TEXT("O"));
	Registry.RegisterTrigger(MakeTrigger(TEXT("TA"), TEXT("A")), TEXT("O"));
	Registry.RegisterTrigger(MakeTrigger(TEXT("TB"), TEXT("B")), TEXT("O"));

	TestEqual(TEXT("First registered wins"), FindTriggerName(Registry, FInputChord(EKeys::SpaceBar), EKeys::Invalid), FName(TEXT("TA")));
	return true;
}

MARKING_MENU_REGISTRY_TEST(FMarkingMenuRegistryUnregisterOwnerIsScopedTest, "UnregisterOwnerIsScoped")
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::RegistryTestHelpers;
	FScopedTestCommands Commands;
	FMarkingMenuRegistry Registry;
	Registry.RegisterContextProvider(TEXT("P1"), MakeProvider(5), 0, TEXT("O1"));
	Registry.RegisterTrigger(MakeTrigger(TEXT("T1"), TEXT("P1")), TEXT("O1"));
	Registry.RegisterContextProvider(TEXT("P2"), MakeProvider(1), 0, TEXT("O2"));
	Registry.RegisterTrigger(MakeTrigger(TEXT("T2"), TEXT("P2")), TEXT("O2"));

	TestEqual(TEXT("O1 wins before unregister"), FindTriggerName(Registry, FInputChord(EKeys::SpaceBar), EKeys::Invalid), FName(TEXT("T1")));
	Registry.UnregisterOwner(TEXT("O1"));
	TestEqual(TEXT("O2 remains"), FindTriggerName(Registry, FInputChord(EKeys::SpaceBar), EKeys::Invalid), FName(TEXT("T2")));
	Registry.UnregisterOwner(TEXT("O2"));
	TestEqual(TEXT("Nothing remains"), FindTriggerName(Registry, FInputChord(EKeys::SpaceBar), EKeys::Invalid), FName(NAME_None));
	return true;
}

MARKING_MENU_REGISTRY_TEST(FMarkingMenuRegistryDisabledTriggerIsSkippedTest, "DisabledTriggerIsSkipped")
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::RegistryTestHelpers;
	FScopedTestCommands Commands;
	FMarkingMenuRegistry Registry;
	Registry.RegisterContextProvider(TEXT("P"), MakeProvider(0), 0, TEXT("O"));
	Registry.RegisterTrigger(MakeTrigger(TEXT("First"), TEXT("P")), TEXT("O"));
	Registry.RegisterTrigger(MakeTrigger(TEXT("Second"), TEXT("P")), TEXT("O"));
	const FInputChord Chord(EKeys::SpaceBar);

	TestEqual(TEXT("All enabled: the earlier trigger wins"), FindTriggerNameWithDisabled(Registry, Chord, EKeys::Invalid, TSet<FName>()), FName(TEXT("First")));
	TestEqual(TEXT("First disabled: Second wins"), FindTriggerNameWithDisabled(Registry, Chord, EKeys::Invalid, TSet<FName>({ FName(TEXT("First")) })), FName(TEXT("Second")));
	TestEqual(TEXT("Both disabled: no match"), FindTriggerNameWithDisabled(Registry, Chord, EKeys::Invalid, TSet<FName>({ FName(TEXT("First")), FName(TEXT("Second")) })), FName(NAME_None));
	return true;
}

MARKING_MENU_REGISTRY_TEST(FMarkingMenuRegistryTriggerInputOverrideTest, "TriggerInputOverride")
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::RegistryTestHelpers;
	FScopedTestCommands Commands;
	FMarkingMenuRegistry Registry;
	Registry.RegisterContextProvider(TEXT("P"), MakeProvider(0), 0, TEXT("O"));
	FMarkingMenuTrigger Trigger = MakeTrigger(TEXT("T"), TEXT("P"));
	Trigger.MouseButton = EKeys::LeftMouseButton;
	Registry.RegisterTrigger(Trigger, TEXT("O"));

	TArray<FMarkingMenuTriggerOverride> Overrides;
	Overrides.Add(MakeInputOverride(TEXT("T"), FInputChord(EKeys::F), EKeys::RightMouseButton));

	TestEqual(TEXT("The command's Space + LMB no longer matches"), FindTriggerNameWithOverrides(Registry, FInputChord(EKeys::SpaceBar), EKeys::LeftMouseButton, Overrides), FName(NAME_None));

	const TOptional<FMarkingMenuTriggerMatch> Match = FindTriggerMatchWithOverrides(Registry, FInputChord(EKeys::F), EKeys::RightMouseButton, Overrides);
	if (!Match.IsSet())
	{
		AddError(TEXT("F + RMB should match T"));
		return false;
	}
	TestEqual(TEXT("F + RMB finds T"), Match->Trigger.Name, FName(TEXT("T")));
	TestEqual(TEXT("The match carries the overridden mouse button"), Match->Trigger.MouseButton, EKeys::RightMouseButton);
	return true;
}

MARKING_MENU_REGISTRY_TEST(FMarkingMenuRegistryTriggerInputOverrideKeyOnlyTest, "TriggerInputOverrideKeyOnly")
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::RegistryTestHelpers;
	FScopedTestCommands Commands;
	FMarkingMenuRegistry Registry;
	Registry.RegisterContextProvider(TEXT("P"), MakeProvider(0), 0, TEXT("O"));
	FMarkingMenuTrigger Trigger = MakeTrigger(TEXT("T"), TEXT("P"));
	Trigger.MouseButton = EKeys::LeftMouseButton;
	Registry.RegisterTrigger(Trigger, TEXT("O"));

	TArray<FMarkingMenuTriggerOverride> Overrides;
	Overrides.Add(MakeInputOverride(TEXT("T"), FInputChord(EKeys::F), EKeys::Invalid));

	const TOptional<FMarkingMenuTriggerMatch> Match = FindTriggerMatchWithOverrides(Registry, FInputChord(EKeys::F), EKeys::Invalid, Overrides);
	if (!Match.IsSet())
	{
		AddError(TEXT("F key-only should match T"));
		return false;
	}
	TestEqual(TEXT("F key-only finds T"), Match->Trigger.Name, FName(TEXT("T")));
	TestFalse(TEXT("The match is key-only"), Match->Trigger.MouseButton.IsValid());
	TestEqual(TEXT("F + LMB finds nothing"), FindTriggerNameWithOverrides(Registry, FInputChord(EKeys::F), EKeys::LeftMouseButton, Overrides), FName(NAME_None));
	return true;
}

MARKING_MENU_REGISTRY_TEST(FMarkingMenuRegistryOverrideWithoutInputUsesCommandTest, "OverrideWithoutInputUsesCommand")
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::RegistryTestHelpers;
	FScopedTestCommands Commands;
	FMarkingMenuRegistry Registry;
	Registry.RegisterContextProvider(TEXT("P"), MakeProvider(0), 0, TEXT("O"));
	Registry.RegisterTrigger(MakeTrigger(TEXT("T"), TEXT("P")), TEXT("O"));

	TArray<FMarkingMenuTriggerOverride> Overrides;
	FMarkingMenuTriggerOverride& Override = Overrides.AddDefaulted_GetRef();
	Override.TriggerName = TEXT("T");
	Override.bEnabled = true;
	Override.bOverrideInput = false;
	Override.Chord = FInputChord(EKeys::F);

	TestEqual(TEXT("Space still finds T"), FindTriggerNameWithOverrides(Registry, FInputChord(EKeys::SpaceBar), EKeys::Invalid, Overrides), FName(TEXT("T")));
	TestEqual(TEXT("F does not find T"), FindTriggerNameWithOverrides(Registry, FInputChord(EKeys::F), EKeys::Invalid, Overrides), FName(NAME_None));
	return true;
}

MARKING_MENU_REGISTRY_TEST(FMarkingMenuRegistryClearedKeyNeverMatchesTest, "ClearedKeyNeverMatches")
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::RegistryTestHelpers;
	FScopedTestCommands Commands;
	FMarkingMenuRegistry Registry;
	Registry.RegisterContextProvider(TEXT("P"), MakeProvider(0), 0, TEXT("O"));
	FMarkingMenuTrigger Trigger = MakeTrigger(TEXT("T"), TEXT("P"));
	Trigger.MouseButton = EKeys::RightMouseButton;
	Registry.RegisterTrigger(Trigger, TEXT("O"));

	// A cleared key that keeps its mouse button: the menu must not open on the button alone or on the old key.
	TArray<FMarkingMenuTriggerOverride> Overrides;
	Overrides.Add(MakeInputOverride(TEXT("T"), FInputChord(), EKeys::RightMouseButton));

	TestEqual(TEXT("Space + RMB finds nothing"), FindTriggerNameWithOverrides(Registry, FInputChord(EKeys::SpaceBar), EKeys::RightMouseButton, Overrides), FName(NAME_None));
	TestEqual(TEXT("Space alone finds nothing"), FindTriggerNameWithOverrides(Registry, FInputChord(EKeys::SpaceBar), EKeys::Invalid, Overrides), FName(NAME_None));
	return true;
}

MARKING_MENU_REGISTRY_TEST(FMarkingMenuRegistryOverrideOntoSharedChordUsesNormalOrderTest, "OverrideOntoSharedChordUsesNormalOrder")
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::RegistryTestHelpers;
	FScopedTestCommands Commands;
	FMarkingMenuRegistry Registry;
	Registry.RegisterContextProvider(TEXT("P"), MakeProvider(0), 0, TEXT("O"));
	FMarkingMenuTrigger First = MakeTrigger(TEXT("First"), TEXT("P"));
	First.Command = FMarkingMenuTestCommands::Get().AltTrigger;
	Registry.RegisterTrigger(First, TEXT("O"));
	Registry.RegisterTrigger(MakeTrigger(TEXT("Second"), TEXT("P")), TEXT("O"));

	TArray<FMarkingMenuTriggerOverride> Overrides;
	Overrides.Add(MakeInputOverride(TEXT("First"), FInputChord(EKeys::SpaceBar), EKeys::Invalid));

	TestEqual(TEXT("Space finds First by registration order"), FindTriggerNameWithOverrides(Registry, FInputChord(EKeys::SpaceBar), EKeys::Invalid, Overrides), FName(TEXT("First")));
	TestEqual(TEXT("F8 finds nothing"), FindTriggerNameWithOverrides(Registry, FInputChord(EKeys::F8), EKeys::Invalid, Overrides), FName(NAME_None));
	return true;
}

MARKING_MENU_REGISTRY_TEST(FMarkingMenuRegistryGetTriggersInRegistrationOrderTest, "GetTriggersInRegistrationOrder")
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::RegistryTestHelpers;
	FScopedTestCommands Commands;
	FMarkingMenuRegistry Registry;
	Registry.RegisterTrigger(MakeTrigger(TEXT("B"), TEXT("P")), TEXT("O"));
	Registry.RegisterTrigger(MakeTrigger(TEXT("A"), TEXT("P")), TEXT("O"));
	Registry.RegisterTrigger(MakeTrigger(TEXT("C"), TEXT("P")), TEXT("O"));

	const TArray<FMarkingMenuTrigger> Triggers = Registry.GetTriggers();
	if (!TestEqual(TEXT("All three are listed"), Triggers.Num(), 3))
	{
		return false;
	}
	TestEqual(TEXT("B was registered first"), Triggers[0].Name, FName(TEXT("B")));
	TestEqual(TEXT("A was registered second"), Triggers[1].Name, FName(TEXT("A")));
	TestEqual(TEXT("C was registered third"), Triggers[2].Name, FName(TEXT("C")));
	return true;
}

MARKING_MENU_REGISTRY_TEST(FMarkingMenuRegistryFindContextProviderTest, "FindContextProvider")
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::RegistryTestHelpers;
	FMarkingMenuRegistry Registry;
	const TSharedRef<FTestContextProvider> Provider = MakeProvider(0);
	Registry.RegisterContextProvider(TEXT("P"), Provider, 0, TEXT("O"));

	const TSharedPtr<const IMarkingMenuContextProvider> Found = Registry.FindContextProvider(TEXT("P"));
	TestTrue(TEXT("P finds the registered provider object"), Found.Get() == static_cast<const IMarkingMenuContextProvider*>(&Provider.Get()));
	TestFalse(TEXT("Unknown finds nothing"), Registry.FindContextProvider(TEXT("Unknown")).IsValid());
	return true;
}

MARKING_MENU_REGISTRY_TEST(FMarkingMenuRegistrySuggestedCommandContextsTest, "SuggestedCommandContexts")
{
	FMarkingMenuRegistry Registry;
	const FName Menu(TEXT("M"));
	const FName OtherMenu(TEXT("Other"));
	Registry.RegisterSuggestedCommandContext(Menu, TEXT("A"), TEXT("O1"));
	Registry.RegisterSuggestedCommandContext(Menu, TEXT("B"), TEXT("O2"));
	Registry.RegisterSuggestedCommandContext(Menu, TEXT("A"), TEXT("O2"));
	Registry.RegisterSuggestedCommandContext(OtherMenu, TEXT("C"), TEXT("O1"));

	const TArray<FName> Expected = { FName(TEXT("A")), FName(TEXT("B")) };
	const TArray<FName> ExpectedOther = { FName(TEXT("C")) };
	TestTrue(TEXT("Registration order without duplicates"), Registry.GetSuggestedCommandContexts(Menu) == Expected);
	TestTrue(TEXT("Other menu has its own context"), Registry.GetSuggestedCommandContexts(OtherMenu) == ExpectedOther);

	Registry.UnregisterOwner(TEXT("O1"));
	TestTrue(TEXT("A survives because O2 also registered it"), Registry.GetSuggestedCommandContexts(Menu) == Expected);
	TestTrue(TEXT("Other menu is empty after O1 is unregistered"), Registry.GetSuggestedCommandContexts(OtherMenu).IsEmpty());

	Registry.UnregisterOwner(TEXT("O2"));
	TestTrue(TEXT("Empty after both owners are unregistered"), Registry.GetSuggestedCommandContexts(Menu).IsEmpty());
	return true;
}

MARKING_MENU_REGISTRY_TEST(FMarkingMenuRegistryContextProviderNamesTest, "ContextProviderNames")
{
	using namespace UE::MarkingMenus::Tests::RegistryTestHelpers;
	FMarkingMenuRegistry Registry;
	Registry.RegisterContextProvider(TEXT("B"), MakeProvider(0), 0, TEXT("O1"));
	Registry.RegisterContextProvider(TEXT("A"), MakeProvider(0), 0, TEXT("O1"));
	Registry.RegisterContextProvider(TEXT("C"), MakeProvider(0), 0, TEXT("O2"));
	Registry.UnregisterOwner(TEXT("O2"));

	const TArray<FName> Expected = { FName(TEXT("A")), FName(TEXT("B")) };
	TestTrue(TEXT("Sorted names without the unregistered provider"), Registry.GetContextProviderNames() == Expected);
	return true;
}

MARKING_MENU_REGISTRY_TEST(FMarkingMenuRegistrySubMenuTargetsTest, "SubMenuTargets")
{
	FMarkingMenuRegistry Registry;
	const FName MenuA(TEXT("A"));
	const FName MenuB(TEXT("B"));
	const FName Entry1(TEXT("E1"));
	const FName Entry2(TEXT("E2"));
	const FName Target1(TEXT("T1"));
	const FName Target2(TEXT("T2"));

	Registry.RegisterSubMenuTarget(MenuA, Entry1, Target1, TEXT("O1"));
	TestEqual(TEXT("Registered target is found"), Registry.FindSubMenuTarget(MenuA, Entry1), Target1);
	TestEqual(TEXT("Other entry has no target"), Registry.FindSubMenuTarget(MenuA, Entry2), FName(NAME_None));
	TestEqual(TEXT("Other menu has no target"), Registry.FindSubMenuTarget(MenuB, Entry1), FName(NAME_None));

	Registry.RegisterSubMenuTarget(MenuA, Entry1, Target2, TEXT("O2"));
	TestEqual(TEXT("Re-registering replaces the target"), Registry.FindSubMenuTarget(MenuA, Entry1), Target2);

	Registry.UnregisterOwner(TEXT("O1"));
	TestEqual(TEXT("The replaced owner no longer matters"), Registry.FindSubMenuTarget(MenuA, Entry1), Target2);

	Registry.UnregisterOwner(TEXT("O2"));
	TestEqual(TEXT("Gone after the owning owner is unregistered"), Registry.FindSubMenuTarget(MenuA, Entry1), FName(NAME_None));
	return true;
}

#undef MARKING_MENU_REGISTRY_TEST

#endif // WITH_DEV_AUTOMATION_TESTS
