// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "CustomMenus/MarkingMenuCustomMenus.h"
#include "Customization/MarkingMenuCustomizationEditing.h"
#include "Customization/MarkingMenuSettingsEdit.h"
#include "Delegates/Delegate.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Framework/Commands/InputChord.h"
#include "IMarkingMenusModule.h"
#include "InputCoreTypes.h"
#include "Internationalization/Internationalization.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenuSettings.h"
#include "MarkingMenuTypes.h"
#include "Registry/MarkingMenuRegistry.h"
#include "ScopedTransaction.h"
#include "Tests/MarkingMenuTestUtils.h"
#include "ToolMenus.h"
#include "UObject/NameTypes.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#define LOCTEXT_NAMESPACE "MarkingMenusCustomMenusTests"

namespace UE::MarkingMenus::Tests::CustomMenusTests
{
	static const FName MenuNameA(TEXT("MarkingMenusTest.Custom.A"));
	static const FName MenuNameB(TEXT("MarkingMenusTest.Custom.B"));
	static const FName TestOwnerName(TEXT("MarkingMenusTest.CustomMenus"));

	static FMarkingMenuCustomMenu MakeCustomMenu(FName InMenuName, const FText& InDisplayName, FName InProviderName)
	{
		FMarkingMenuCustomMenu CustomMenu;
		CustomMenu.MenuName = InMenuName;
		CustomMenu.DisplayName = InDisplayName;
		CustomMenu.ProviderName = InProviderName;
		return CustomMenu;
	}

	/** Removes everything a sync test registers with the live module, whether or not the test passed. */
	struct FScopedCustomMenusCleanup
	{
		FScopedCustomMenusCleanup()
		{
			Cleanup();
		}

		~FScopedCustomMenusCleanup()
		{
			Cleanup();
		}

		FScopedCustomMenusCleanup(const FScopedCustomMenusCleanup&) = delete;
		FScopedCustomMenusCleanup& operator=(const FScopedCustomMenusCleanup&) = delete;

	private:
		static void Cleanup()
		{
			if (IMarkingMenusModule::IsAvailable())
			{
				IMarkingMenusModule::Get().UnregisterOwner(TestOwnerName);
			}
			if (UToolMenus* ToolMenus = UToolMenus::TryGet())
			{
				ToolMenus->RemoveMenu(MenuNameA);
				ToolMenus->RemoveMenu(MenuNameB);
			}
		}
	};

	/** The registered trigger named InName, or null. The pointer is only valid until InTriggers changes. */
	static const FMarkingMenuTrigger* FindTrigger(const TArray<FMarkingMenuTrigger>& InTriggers, FName InName)
	{
		return InTriggers.FindByPredicate([InName](const FMarkingMenuTrigger& InTrigger)
		{
			return InTrigger.Name == InName;
		});
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuCustomMenusMakeTriggerTest, "Editor.MarkingMenus.CustomMenus.MakeTrigger", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuCustomMenusMakeTriggerTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private::CustomMenus;
	using namespace UE::MarkingMenus::Tests::CustomMenusTests;

	const FMarkingMenuCustomMenu CustomMenu = MakeCustomMenu(MenuNameA, LOCTEXT("MakeTriggerName", "Test Menu"), TEXT("MarkingMenusTest.Provider"));
	const FMarkingMenuTrigger Trigger = MakeCustomMenuTrigger(CustomMenu);

	TestEqual(TEXT("Trigger name is the menu name"), Trigger.Name, MenuNameA);
	TestEqual(TEXT("Menu name is the menu name"), Trigger.MenuName, MenuNameA);
	TestEqual(TEXT("Provider name"), Trigger.ProviderName, FName(TEXT("MarkingMenusTest.Provider")));
	TestFalse(TEXT("No command"), Trigger.Command.IsValid());
	TestTrue(TEXT("Key-only"), Trigger.MouseButton == EKeys::Invalid);
	TestTrue(TEXT("Tap passes through"), Trigger.TapBehavior == EMarkingMenuTapBehavior::PassThrough);
	TestTrue(TEXT("Display name"), Trigger.DisplayName.EqualTo(CustomMenu.DisplayName));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuCustomMenusSyncRegistersAndUnregistersTest, "Editor.MarkingMenus.CustomMenus.SyncRegistersAndUnregisters", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuCustomMenusSyncRegistersAndUnregistersTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private::CustomMenus;
	using namespace UE::MarkingMenus::Tests::CustomMenusTests;

	UToolMenus* ToolMenus = UToolMenus::TryGet();
	TestNotNull(TEXT("ToolMenus is available"), ToolMenus);
	if (ToolMenus == nullptr)
	{
		return false;
	}

	UMarkingMenuUserSettings* Settings = NewObject<UMarkingMenuUserSettings>();
	TestNotNull(TEXT("Settings object"), Settings);
	if (Settings == nullptr)
	{
		return false;
	}

	// NewObject copies the CDO's arrays, which hold the user's saved config.
	Settings->Menus.Reset();
	Settings->CustomMenus.Reset();
	Settings->Triggers.Reset();

	const FText DisplayNameA = LOCTEXT("SyncNameA", "Test Menu A");
	const FText DisplayNameB = LOCTEXT("SyncNameB", "Test Menu B");
	Settings->CustomMenus.Add(MakeCustomMenu(MenuNameA, DisplayNameA, TEXT("MarkingMenusTest.ProviderA")));
	Settings->CustomMenus.Add(MakeCustomMenu(MenuNameB, DisplayNameB, TEXT("MarkingMenusTest.ProviderB")));

	FScopedCustomMenusCleanup Cleanup;
	IMarkingMenusModule& Module = IMarkingMenusModule::Get();
	const FToolMenuOwner Owner(TestOwnerName);

	SyncCustomMenus(*Settings, Module, Owner);

	TArray<FMarkingMenuTrigger> Triggers = Module.GetTriggers();
	const FMarkingMenuTrigger* TriggerA = FindTrigger(Triggers, MenuNameA);
	const FMarkingMenuTrigger* TriggerB = FindTrigger(Triggers, MenuNameB);
	TestNotNull(TEXT("Trigger A is registered"), TriggerA);
	TestNotNull(TEXT("Trigger B is registered"), TriggerB);
	if (TriggerA == nullptr || TriggerB == nullptr)
	{
		return false;
	}

	TestTrue(TEXT("Trigger A display name"), TriggerA->DisplayName.EqualTo(DisplayNameA));
	TestTrue(TEXT("Trigger B display name"), TriggerB->DisplayName.EqualTo(DisplayNameB));
	TestEqual(TEXT("Trigger A provider"), TriggerA->ProviderName, FName(TEXT("MarkingMenusTest.ProviderA")));
	TestEqual(TEXT("Trigger B provider"), TriggerB->ProviderName, FName(TEXT("MarkingMenusTest.ProviderB")));
	TestTrue(TEXT("Menu A is registered"), ToolMenus->IsMenuRegistered(MenuNameA));
	TestTrue(TEXT("Menu B is registered"), ToolMenus->IsMenuRegistered(MenuNameB));

	Settings->CustomMenus.RemoveAt(1);
	SyncCustomMenus(*Settings, Module, Owner);

	Triggers = Module.GetTriggers();
	TestNotNull(TEXT("Trigger A remains"), FindTrigger(Triggers, MenuNameA));
	TestNull(TEXT("Trigger B is gone"), FindTrigger(Triggers, MenuNameB));
	TestTrue(TEXT("Menu B stays registered"), ToolMenus->IsMenuRegistered(MenuNameB));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuCustomMenusTriggerMatchesOnlyOverrideInputTest, "Editor.MarkingMenus.CustomMenus.TriggerMatchesOnlyOverrideInput", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuCustomMenusTriggerMatchesOnlyOverrideInputTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private::CustomMenus;
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::CustomMenusTests;

	const FName ProviderName(TEXT("MarkingMenusTest.Provider"));
	FMarkingMenuRegistry Registry;
	Registry.RegisterContextProvider(ProviderName, MakeShared<FTestContextProvider>(), 0, TEXT("MarkingMenusTest.Owner"));
	Registry.RegisterTrigger(MakeCustomMenuTrigger(MakeCustomMenu(MenuNameA, FText::GetEmpty(), ProviderName)), TEXT("MarkingMenusTest.Owner"));

	const FInputChord CtrlK(EModifierKey::Control, EKeys::K);
	const FMarkingMenuInvocation Invocation{};

	const TOptional<FMarkingMenuTriggerMatch> WithoutOverride = Registry.FindBestTrigger(CtrlK, EKeys::Invalid, Invocation, [](FName) -> const FMarkingMenuTriggerOverride*
	{
		return nullptr;
	});
	TestFalse(TEXT("No match without an input override"), WithoutOverride.IsSet());

	FMarkingMenuTriggerOverride InputOverride;
	InputOverride.TriggerName = MenuNameA;
	InputOverride.bEnabled = true;
	InputOverride.bOverrideInput = true;
	InputOverride.Chord = CtrlK;
	InputOverride.MouseButton = EKeys::Invalid;

	const TOptional<FMarkingMenuTriggerMatch> WithOverride = Registry.FindBestTrigger(CtrlK, EKeys::Invalid, Invocation, [&InputOverride](FName InTriggerName) -> const FMarkingMenuTriggerOverride*
	{
		return InTriggerName == InputOverride.TriggerName ? &InputOverride : nullptr;
	});
	TestTrue(TEXT("Match with the input override"), WithOverride.IsSet());
	if (WithOverride.IsSet())
	{
		TestEqual(TEXT("The custom trigger matched"), WithOverride->Trigger.Name, MenuNameA);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuCustomMenusUndoRestoresEditTest, "Editor.MarkingMenus.CustomMenus.UndoRestoresEdit", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuCustomMenusUndoRestoresEditTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Private::CustomMenus;
	using namespace UE::MarkingMenus::Tests;

	// Keeps the test's undo step out of the user's history.
	FScopedMarkingMenuSettingsSandbox Sandbox;
	if (GEditor == nullptr || !Sandbox.IsValid())
	{
		AddWarning(TEXT("GEditor is not available; skipping the undo test."));
		return true;
	}

	TStrongObjectPtr<UMarkingMenuUserSettings> Settings(NewObject<UMarkingMenuUserSettings>());
	if (!Settings.IsValid())
	{
		AddError(TEXT("NewObject returned null."));
		return false;
	}

	// NewObject copies the CDO's arrays, which hold the user's saved config.
	Settings->Menus.Reset();
	Settings->CustomMenus.Reset();
	Settings->Triggers.Reset();
	Settings->SetFlags(RF_Transactional);

	int32 UndoneCount = 0;
	const FDelegateHandle UndoneHandle = OnUserSettingsChanged().AddLambda([&UndoneCount]()
	{
		++UndoneCount;
	});

	{
		const FScopedTransaction Transaction(LOCTEXT("UndoTestAdd", "Add Custom Marking Menu"));
		Settings->Modify();
		Editing::AddCustomMenu(*Settings, TEXT("MarkingMenusTest.Provider"));
	}
	TestEqual(TEXT("The edit added one menu"), Settings->CustomMenus.Num(), 1);

	// Without a recorded transaction, UndoTransaction would undo the user's previous editor transaction.
	if (!GEditor->IsObjectInTransactionBuffer(Settings.Get()))
	{
		AddError(TEXT("The test transaction was not recorded, so Undo was not run."));
		OnUserSettingsChanged().Remove(UndoneHandle);
		return false;
	}

	TestTrue(TEXT("Undo succeeds"), GEditor->UndoTransaction());
	TestEqual(TEXT("Undo removes the menu"), Settings->CustomMenus.Num(), 0);

	TestTrue(TEXT("Redo succeeds"), GEditor->RedoTransaction());
	TestEqual(TEXT("Redo restores the menu"), Settings->CustomMenus.Num(), 1);

	TestEqual(TEXT("A non-CDO object does not broadcast"), UndoneCount, 0);

	OnUserSettingsChanged().Remove(UndoneHandle);
	return true;
}

#undef LOCTEXT_NAMESPACE

#endif // WITH_DEV_AUTOMATION_TESTS
