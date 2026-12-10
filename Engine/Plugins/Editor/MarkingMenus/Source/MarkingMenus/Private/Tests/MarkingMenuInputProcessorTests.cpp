// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "Framework/Commands/InputChord.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/Commands/UICommandInfo.h"
#include "GenericPlatform/GenericApplication.h"
#include "Input/Events.h"
#include "Input/MarkingMenuInputProcessor.h"
#include "InputCoreTypes.h"
#include "Internationalization/Text.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenuTypes.h"
#include "Math/Vector2D.h"
#include "Registry/MarkingMenuRegistry.h"
#include "Templates/SharedPointer.h"
#include "Tests/MarkingMenuTestUtils.h"
#include "Textures/SlateIcon.h"
#include "ToolMenu.h"
#include "ToolMenuDelegates.h"
#include "ToolMenuEntry.h"
#include "ToolMenuSection.h"
#include "UObject/NameTypes.h"
#include "Widgets/MarkingMenuViewState.h"

class SWindow;

namespace UE::MarkingMenus::Tests::Input
{
	static constexpr const ANSICHAR* InputTestMenuName = "MarkingMenusTest.Input";
	static constexpr const ANSICHAR* InputTestProviderName = "MarkingMenusTest.Input.Provider";
	static constexpr const ANSICHAR* InputTestOwnerName = "MarkingMenusTest.Input";
	static constexpr const ANSICHAR* InputTestSharedMenuName = "MarkingMenusTest.Input.Shared";
	static constexpr const ANSICHAR* InputTestNoMatchProviderName = "MarkingMenusTest.Input.NoMatchProvider";

	/** N holds "Up", which counts its runs. E holds "Off", which counts its runs and can execute only while bInOffEnabled. */
	static void InputTest_PopulateMenu(UToolMenu& InMenu, int32& InOutUpCount, int32& InOutOffCount, const bool& bInOffEnabled)
	{
		InMenu.AddSection("N").AddMenuEntry("Up", FText::FromString(TEXT("Up")), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([&InOutUpCount]() { ++InOutUpCount; })));
		InMenu.AddSection("E").AddMenuEntry(
			"Off",
			FText::FromString(TEXT("Off")),
			FText::GetEmpty(),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([&InOutOffCount]() { ++InOutOffCount; }), FCanExecuteAction::CreateLambda([&bInOffEnabled]() { return bInOffEnabled; })));
	}

	/** N holds "Shared", which counts its runs. */
	static void InputTest_PopulateSharedMenu(UToolMenu& InMenu, int32& InOutSharedCount)
	{
		InMenu.AddSection("N").AddMenuEntry("Shared", FText::FromString(TEXT("Shared")), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([&InOutSharedCount]() { ++InOutSharedCount; })));
	}

	static FPointerEvent InputTest_MakeMouseWheel(const FVector2f& InScreenPosition)
	{
		return FPointerEvent(0u, InScreenPosition, InScreenPosition, TSet<FKey>(), EKeys::Invalid, 1.0f, FModifierKeysState());
	}

	/**
	 * A processor over a fake host with the cursor at (100,100). Trigger "T" on the test Space command opens
	 * MarkingMenusTest.Input (see InputTest_PopulateMenu), and MarkingMenusTest.Input.Shared is ready for
	 * RegisterSharedTrigger (see InputTest_PopulateSharedMenu). Each test builds its own, so each test registers and
	 * removes the menus.
	 */
	struct FInputTestFixture
	{
		explicit FInputTestFixture(EMarkingMenuTapBehavior InTapBehavior = EMarkingMenuTapBehavior::PassThrough);

		FInputTestFixture(const FInputTestFixture&) = delete;
		FInputTestFixture& operator=(const FInputTestFixture&) = delete;

		/**
		 * Registers a trigger that uses the fixture's owner and the provider named InProviderName, the fixture's own by
		 * default. An Invalid InMouseButton makes it key-only.
		 */
		void RegisterTrigger(FName InTriggerName, const TSharedPtr<FUICommandInfo>& InCommand, FName InMenuName, EMarkingMenuTapBehavior InTapBehavior, FKey InMouseButton = EKeys::Invalid, FName InProviderName = InputTestProviderName);

		/** Registers key+mouse trigger "M": the test F9 command with the left mouse button, opening MarkingMenusTest.Input. */
		void RegisterMouseTrigger();

		/**
		 * Registers key+mouse trigger "S": the test Space command, which "T" also uses, with the right mouse button,
		 * opening MarkingMenusTest.Input.Shared through the provider named InProviderName.
		 */
		void RegisterSharedTrigger(FName InProviderName = InputTestProviderName);

		/** Presses Space at t=0 and ticks at t=0.2, the hold delay. Adds an error and returns false unless that engages the menu. */
		bool HoldToEngaged(FAutomationTestBase& InTest);

		/**
		 * Needs RegisterMouseTrigger. At t=0, presses F9 and then the left button at (100,100). Adds an error and returns
		 * false unless F9 passes through and the press engages the menu.
		 */
		bool ClickToEngaged(FAutomationTestBase& InTest);

		// First, so it is destroyed last: TCommands::Unregister requires that nothing else still refers to the commands.
		FScopedTestCommands Commands;

		int32 UpCount = 0;
		int32 OffCount = 0;
		bool bOffEnabled = false;
		int32 SharedCount = 0;

		FScopedTestMenu Menu;
		FScopedTestMenu SharedMenu;
		TSharedRef<FTestContextProvider> Provider;
		TSharedRef<FMarkingMenuRegistry> Registry;
		TSharedRef<FFakeInputHost> Host;
		TSharedRef<FMarkingMenuInputProcessor> Processor;
	};

	FInputTestFixture::FInputTestFixture(EMarkingMenuTapBehavior InTapBehavior)
		: Menu(InputTestMenuName, [this](UToolMenu& InMenu) { InputTest_PopulateMenu(InMenu, UpCount, OffCount, bOffEnabled); })
		, SharedMenu(InputTestSharedMenuName, [this](UToolMenu& InMenu) { InputTest_PopulateSharedMenu(InMenu, SharedCount); })
		, Provider(MakeShared<FTestContextProvider>())
		, Registry(MakeShared<FMarkingMenuRegistry>())
		, Host(MakeShared<FFakeInputHost>())
		, Processor(MakeShared<FMarkingMenuInputProcessor>(Host, Registry))
	{
		Registry->RegisterContextProvider(InputTestProviderName, Provider, 0, InputTestOwnerName);
		RegisterTrigger("T", FMarkingMenuTestCommands::Get().Trigger, InputTestMenuName, InTapBehavior);
		Host->CursorPosition = FVector2f(100.0f, 100.0f);
	}

	void FInputTestFixture::RegisterTrigger(FName InTriggerName, const TSharedPtr<FUICommandInfo>& InCommand, FName InMenuName, EMarkingMenuTapBehavior InTapBehavior, FKey InMouseButton, FName InProviderName)
	{
		FMarkingMenuTrigger Trigger;
		Trigger.Name = InTriggerName;
		Trigger.ProviderName = InProviderName;
		Trigger.MenuName = InMenuName;
		Trigger.Command = InCommand;
		Trigger.MouseButton = InMouseButton;
		Trigger.TapBehavior = InTapBehavior;
		Registry->RegisterTrigger(Trigger, InputTestOwnerName);
	}

	void FInputTestFixture::RegisterMouseTrigger()
	{
		RegisterTrigger("M", FMarkingMenuTestCommands::Get().MouseTrigger, InputTestMenuName, EMarkingMenuTapBehavior::PassThrough, EKeys::LeftMouseButton);
	}

	void FInputTestFixture::RegisterSharedTrigger(FName InProviderName)
	{
		RegisterTrigger("S", FMarkingMenuTestCommands::Get().Trigger, InputTestSharedMenuName, EMarkingMenuTapBehavior::PassThrough, EKeys::RightMouseButton, InProviderName);
	}

	bool FInputTestFixture::HoldToEngaged(FAutomationTestBase& InTest)
	{
		Host->CurrentTime = 0.0;
		if (!Processor->ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar)))
		{
			InTest.AddError(TEXT("Space did not arm."));
			return false;
		}

		Host->CurrentTime = 0.2;
		Processor->ProcessTick();
		if (Processor->GetState() != EMarkingMenuInputState::Engaged)
		{
			InTest.AddError(TEXT("Holding Space for the hold delay did not engage the menu."));
			return false;
		}
		return true;
	}

	bool FInputTestFixture::ClickToEngaged(FAutomationTestBase& InTest)
	{
		Host->CurrentTime = 0.0;
		if (Processor->ProcessKeyDown(MakeKeyEvent(EKeys::F9)))
		{
			InTest.AddError(TEXT("F9 down was consumed instead of passing through."));
			return false;
		}

		const bool bPressConsumed = Processor->ProcessMouseButtonDown(MakeMouseButton(EKeys::LeftMouseButton, FVector2f(100.0f, 100.0f)));
		if (!bPressConsumed || Processor->GetState() != EMarkingMenuInputState::Engaged)
		{
			InTest.AddError(TEXT("Pressing the left button with F9 held did not engage the menu."));
			return false;
		}
		return true;
	}

	/**
	 * Needs RegisterMouseTrigger. ClickToEngaged, then releases the left button at t=0.1 without moving. Adds an error and
	 * returns false unless the release is consumed and the menu stays open (click fallback).
	 */
	static bool InputTest_QuickClickToFallback(FInputTestFixture& InFixture, FAutomationTestBase& InTest)
	{
		if (!InFixture.ClickToEngaged(InTest))
		{
			return false;
		}

		InFixture.Host->CurrentTime = 0.1;
		const bool bReleaseConsumed = InFixture.Processor->ProcessMouseButtonUp(MakeMouseButton(EKeys::LeftMouseButton, FVector2f(100.0f, 100.0f)));
		if (!bReleaseConsumed || InFixture.Processor->GetState() != EMarkingMenuInputState::Engaged || InFixture.Host->HideCount != 0)
		{
			InTest.AddError(TEXT("A quick click did not keep the menu open."));
			return false;
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputTapReplaysKeyTest, "Editor.MarkingMenus.Input.TapReplaysKey", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputTapReplaysKeyTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;

	TestTrue(TEXT("Space down is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar)));
	TestEqual(TEXT("Armed after Space down"), Processor.GetState(), EMarkingMenuInputState::Armed);

	Host.CurrentTime = 0.1;
	TestFalse(TEXT("Space up passes through after the replayed down"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::SpaceBar)));
	if (TestEqual(TEXT("One replayed key down"), Host.ReplayedDowns.Num(), 1))
	{
		TestEqual(TEXT("Replayed key down is Space"), Host.ReplayedDowns[0].GetKey(), EKeys::SpaceBar);
	}
	TestEqual(TEXT("Menu never shown"), Host.ShowCount, 0);
	TestEqual(TEXT("Idle after the tap"), Processor.GetState(), EMarkingMenuInputState::Idle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputTapWithConsumeDropsKeyTest, "Editor.MarkingMenus.Input.TapWithConsumeDropsKey", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputTapWithConsumeDropsKeyTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture(EMarkingMenuTapBehavior::Consume);
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;

	TestTrue(TEXT("Space down is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar)));
	TestEqual(TEXT("Armed after Space down"), Processor.GetState(), EMarkingMenuInputState::Armed);

	Host.CurrentTime = 0.1;
	TestTrue(TEXT("Space up is consumed"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::SpaceBar)));
	TestEqual(TEXT("No replayed key down"), Host.ReplayedDowns.Num(), 0);
	TestEqual(TEXT("Menu never shown"), Host.ShowCount, 0);
	TestEqual(TEXT("Idle after the tap"), Processor.GetState(), EMarkingMenuInputState::Idle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputHoldShowsMenuTest, "Editor.MarkingMenus.Input.HoldShowsMenu", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputHoldShowsMenuTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;

	TestTrue(TEXT("Space down is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar)));
	Host.CurrentTime = 0.2;
	Processor.ProcessTick();
	TestEqual(TEXT("Engaged after the hold delay"), Processor.GetState(), EMarkingMenuInputState::Engaged);
	TestEqual(TEXT("Overlay shown once"), Host.ShowCount, 1);

	const TSharedPtr<const FMarkingMenuViewState> ViewState = Host.ShownViewState;
	if (!ViewState.IsValid())
	{
		AddError(TEXT("No view state was passed to the overlay."));
		return false;
	}
	TestTrue(TEXT("Menu is drawn after a hold"), ViewState->bMenuVisible);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputHoldThenReleaseOnSlotExecutesNextTickTest, "Editor.MarkingMenus.Input.HoldThenReleaseOnSlotExecutesNextTick", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputHoldThenReleaseOnSlotExecutesNextTickTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;
	if (!Fixture.HoldToEngaged(*this))
	{
		return false;
	}

	TestTrue(TEXT("Mouse move is consumed"), Processor.ProcessMouseMove(MakeMouseMove(FVector2f(100.0f, 60.0f))));
	TestTrue(TEXT("Space up is consumed"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::SpaceBar)));
	TestEqual(TEXT("Up has not run inside the input callback"), Fixture.UpCount, 0);
	TestEqual(TEXT("Overlay hidden once"), Host.HideCount, 1);
	TestEqual(TEXT("Idle after the release"), Processor.GetState(), EMarkingMenuInputState::Idle);

	Processor.ProcessTick();
	TestEqual(TEXT("Up ran on the next tick"), Fixture.UpCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputFlickExecutesWithoutMenuTest, "Editor.MarkingMenus.Input.FlickExecutesWithoutMenu", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputFlickExecutesWithoutMenuTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;

	TestTrue(TEXT("Space down is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar)));
	Host.CurrentTime = 0.05;
	TestTrue(TEXT("Mouse move is consumed"), Processor.ProcessMouseMove(MakeMouseMove(FVector2f(100.0f, 60.0f))));
	TestEqual(TEXT("Engaged by the flick"), Processor.GetState(), EMarkingMenuInputState::Engaged);

	const TSharedPtr<const FMarkingMenuViewState> ViewState = Host.ShownViewState;
	if (!ViewState.IsValid())
	{
		AddError(TEXT("No view state was passed to the overlay."));
		return false;
	}
	TestFalse(TEXT("Menu is not drawn during a flick"), ViewState->bMenuVisible);

	TestTrue(TEXT("Space up is consumed"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::SpaceBar)));
	Processor.ProcessTick();
	TestEqual(TEXT("Up ran"), Fixture.UpCount, 1);
	TestEqual(TEXT("No replayed key down"), Host.ReplayedDowns.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputReleaseInCenterCancelsTest, "Editor.MarkingMenus.Input.ReleaseInCenterCancels", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputReleaseInCenterCancelsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;
	if (!Fixture.HoldToEngaged(*this))
	{
		return false;
	}

	TestTrue(TEXT("Space up is consumed"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::SpaceBar)));
	Processor.ProcessTick();
	TestEqual(TEXT("Up did not run"), Fixture.UpCount, 0);
	TestEqual(TEXT("No replayed key down"), Host.ReplayedDowns.Num(), 0);
	TestEqual(TEXT("Idle after the release"), Processor.GetState(), EMarkingMenuInputState::Idle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputKeyRepeatConsumedTest, "Editor.MarkingMenus.Input.KeyRepeatConsumed", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputKeyRepeatConsumedTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;

	TestTrue(TEXT("Space down is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar)));
	TestTrue(TEXT("Repeat while Armed is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar, true)));
	TestEqual(TEXT("Still Armed"), Processor.GetState(), EMarkingMenuInputState::Armed);

	Host.CurrentTime = 0.2;
	Processor.ProcessTick();
	if (!TestEqual(TEXT("Engaged after the hold delay"), Processor.GetState(), EMarkingMenuInputState::Engaged))
	{
		return false;
	}
	TestTrue(TEXT("Repeat while Engaged is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar, true)));
	TestEqual(TEXT("Still Engaged"), Processor.GetState(), EMarkingMenuInputState::Engaged);
	TestEqual(TEXT("No replayed key down"), Host.ReplayedDowns.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputEscapeCancelsAndDrainsKeyUpTest, "Editor.MarkingMenus.Input.EscapeCancelsAndDrainsKeyUp", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputEscapeCancelsAndDrainsKeyUpTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;
	if (!Fixture.HoldToEngaged(*this))
	{
		return false;
	}

	TestTrue(TEXT("Escape is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::Escape)));
	TestEqual(TEXT("Draining after Escape"), Processor.GetState(), EMarkingMenuInputState::Draining);
	TestEqual(TEXT("Overlay hidden once"), Host.HideCount, 1);

	TestTrue(TEXT("Space up is consumed"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::SpaceBar)));
	TestEqual(TEXT("Idle after the drained key up"), Processor.GetState(), EMarkingMenuInputState::Idle);

	Processor.ProcessTick();
	TestEqual(TEXT("Up did not run"), Fixture.UpCount, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputClickSelectsWhileHoldingTest, "Editor.MarkingMenus.Input.ClickSelectsWhileHolding", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputClickSelectsWhileHoldingTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	if (!Fixture.HoldToEngaged(*this))
	{
		return false;
	}

	const FVector2f NorthPosition(100.0f, 60.0f);
	TestTrue(TEXT("Mouse move is consumed"), Processor.ProcessMouseMove(MakeMouseMove(NorthPosition)));
	TestTrue(TEXT("Left click is consumed"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::LeftMouseButton, NorthPosition)));
	TestEqual(TEXT("Draining after the click"), Processor.GetState(), EMarkingMenuInputState::Draining);

	TestTrue(TEXT("Left button release is consumed"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::LeftMouseButton, NorthPosition)));
	TestTrue(TEXT("Space up is consumed"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::SpaceBar)));
	TestEqual(TEXT("Idle after the drained key up"), Processor.GetState(), EMarkingMenuInputState::Idle);
	TestEqual(TEXT("Up has not run inside an input callback"), Fixture.UpCount, 0);

	Processor.ProcessTick();
	TestEqual(TEXT("Up ran on the next tick"), Fixture.UpCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputOtherInputWhileArmedReplaysKeyDownTest, "Editor.MarkingMenus.Input.OtherInputWhileArmedReplaysKeyDown", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputOtherInputWhileArmedReplaysKeyDownTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	{
		FInputTestFixture Fixture;
		FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
		FFakeInputHost& Host = *Fixture.Host;

		TestTrue(TEXT("W: Space down is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar)));
		TestFalse(TEXT("W: W down passes through"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::W)));
		if (TestEqual(TEXT("W: one replayed key down"), Host.ReplayedDowns.Num(), 1))
		{
			TestEqual(TEXT("W: replayed key down is Space"), Host.ReplayedDowns[0].GetKey(), EKeys::SpaceBar);
		}
		TestEqual(TEXT("W: Idle"), Processor.GetState(), EMarkingMenuInputState::Idle);
		TestFalse(TEXT("W: the following Space up passes through"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::SpaceBar)));
	}
	{
		FInputTestFixture Fixture;
		FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
		FFakeInputHost& Host = *Fixture.Host;

		TestTrue(TEXT("Click: Space down is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar)));
		TestFalse(TEXT("Click: left click passes through"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::LeftMouseButton, FVector2f(100.0f, 100.0f))));
		if (TestEqual(TEXT("Click: one replayed key down"), Host.ReplayedDowns.Num(), 1))
		{
			TestEqual(TEXT("Click: replayed key down is Space"), Host.ReplayedDowns[0].GetKey(), EKeys::SpaceBar);
		}
		TestEqual(TEXT("Click: Idle"), Processor.GetState(), EMarkingMenuInputState::Idle);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputDoesNotArmWhenBlockedTest, "Editor.MarkingMenus.Input.DoesNotArmWhenBlocked", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputDoesNotArmWhenBlockedTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;

	const auto ExpectRefused = [this, &Processor](const TCHAR* InCase, const FKeyEvent& InKeyEvent)
	{
		const FString Case(InCase);
		TestFalse(*(Case + TEXT(": the key passes through")), Processor.ProcessKeyDown(InKeyEvent));
		TestEqual(*(Case + TEXT(": still Idle")), Processor.GetState(), EMarkingMenuInputState::Idle);
	};

	Host.bTextEntryFocused = true;
	ExpectRefused(TEXT("Text entry focused"), MakeKeyEvent(EKeys::SpaceBar));
	Host.bTextEntryFocused = false;

	Host.bModalOrMenuOpen = true;
	ExpectRefused(TEXT("Modal or menu open"), MakeKeyEvent(EKeys::SpaceBar));
	Host.bModalOrMenuOpen = false;

	Host.bMouseBusy = true;
	ExpectRefused(TEXT("Mouse busy"), MakeKeyEvent(EKeys::SpaceBar));
	Host.bMouseBusy = false;

	Host.bEnabled = false;
	ExpectRefused(TEXT("Kill switch off"), MakeKeyEvent(EKeys::SpaceBar));
	Host.bEnabled = true;

	Fixture.Provider->MatchIndex = INDEX_NONE;
	ExpectRefused(TEXT("Provider does not match"), MakeKeyEvent(EKeys::SpaceBar));
	Fixture.Provider->MatchIndex = 0;

	{
		// A second trigger and menu, so the shared fixture menu stays intact.
		const FScopedTestMenu SeparatorOnlyMenu("MarkingMenusTest.Input.SeparatorOnly", [](UToolMenu& InMenu)
		{
			InMenu.AddSection("Main").AddSeparator("Separator");
		});
		Fixture.RegisterTrigger("T2", FMarkingMenuTestCommands::Get().AltTrigger, "MarkingMenusTest.Input.SeparatorOnly", EMarkingMenuTapBehavior::PassThrough);
		ExpectRefused(TEXT("Menu with only a separator"), MakeKeyEvent(EKeys::F8));
	}

	ExpectRefused(TEXT("Repeat event"), MakeKeyEvent(EKeys::SpaceBar, true));

	const TSharedPtr<SWindow> SavedWindow = Host.Window;
	Host.Window = nullptr;
	ExpectRefused(TEXT("No window under the cursor"), MakeKeyEvent(EKeys::SpaceBar));
	Host.Window = SavedWindow;

	// Shows that the refusals above came from the condition each one set, not from a broken fixture.
	TestTrue(TEXT("Control: Space arms when nothing blocks it"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar)));
	TestEqual(TEXT("Control: Armed"), Processor.GetState(), EMarkingMenuInputState::Armed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputReplayIsNotReArmedTest, "Editor.MarkingMenus.Input.ReplayIsNotReArmed", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputReplayIsNotReArmedTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	// Declared before the fixture so it outlives the host that holds OnReplay.
	TArray<bool> ReentrantResults;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;
	Host.OnReplay = [&Processor, &ReentrantResults]()
	{
		ReentrantResults.Add(Processor.ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar)));
	};

	TestTrue(TEXT("Space down is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar)));
	Host.CurrentTime = 0.1;
	TestFalse(TEXT("Space up passes through after the replayed down"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::SpaceBar)));
	TestTrue(TEXT("The tap was replayed"), ReentrantResults.Num() > 0);
	TestFalse(TEXT("A Space down sent during the replay is not consumed"), ReentrantResults.Contains(true));
	TestEqual(TEXT("Idle after the tap"), Processor.GetState(), EMarkingMenuInputState::Idle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputDeactivationResetsToIdleTest, "Editor.MarkingMenus.Input.DeactivationResetsToIdle", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputDeactivationResetsToIdleTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;

	TestTrue(TEXT("Armed: Space down is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar)));
	Host.bApplicationActive = false;
	Processor.ProcessTick();
	TestEqual(TEXT("Armed: Idle after deactivation"), Processor.GetState(), EMarkingMenuInputState::Idle);
	TestEqual(TEXT("Armed: no replayed key down"), Host.ReplayedDowns.Num(), 0);

	Host.bApplicationActive = true;
	if (!Fixture.HoldToEngaged(*this))
	{
		return false;
	}
	Host.bApplicationActive = false;
	Processor.ProcessTick();
	TestEqual(TEXT("Engaged: Idle after deactivation"), Processor.GetState(), EMarkingMenuInputState::Idle);
	TestEqual(TEXT("Engaged: overlay hidden once"), Host.HideCount, 1);

	Host.bApplicationActive = true;
	if (!Fixture.HoldToEngaged(*this))
	{
		return false;
	}
	const FVector2f NorthPosition(100.0f, 60.0f);
	Processor.ProcessMouseMove(MakeMouseMove(NorthPosition));
	Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::LeftMouseButton, NorthPosition));
	if (!TestEqual(TEXT("Draining: after a click-select"), Processor.GetState(), EMarkingMenuInputState::Draining))
	{
		return false;
	}
	Host.bApplicationActive = false;
	Processor.ProcessTick();
	TestEqual(TEXT("Draining: Idle after deactivation"), Processor.GetState(), EMarkingMenuInputState::Idle);
	TestEqual(TEXT("Draining: the clicked entry still ran"), Fixture.UpCount, 1);

	Host.bApplicationActive = true;
	TestFalse(TEXT("Draining: a later left button release passes through"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::LeftMouseButton, NorthPosition)));
	TestTrue(TEXT("Space arms again"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar)));
	TestEqual(TEXT("Armed again"), Processor.GetState(), EMarkingMenuInputState::Armed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputWindowClosedCancelsTest, "Editor.MarkingMenus.Input.WindowClosedCancels", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputWindowClosedCancelsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;
	if (!Fixture.HoldToEngaged(*this))
	{
		return false;
	}

	const TWeakPtr<SWindow> WeakWindow = Host.Window;
	Host.Window.Reset();
	if (WeakWindow.IsValid())
	{
		AddError(TEXT("Something still holds a strong reference to the window, so the test cannot close it."));
		return false;
	}

	Processor.ProcessTick();
	TestEqual(TEXT("Draining after the window closed"), Processor.GetState(), EMarkingMenuInputState::Draining);
	TestEqual(TEXT("Overlay hidden once"), Host.HideCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputMissedKeyUpRearmsTest, "Editor.MarkingMenus.Input.MissedKeyUpRearms", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputMissedKeyUpRearmsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	if (!Fixture.HoldToEngaged(*this))
	{
		return false;
	}

	TestTrue(TEXT("Escape is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::Escape)));
	if (!TestEqual(TEXT("Draining after Escape"), Processor.GetState(), EMarkingMenuInputState::Draining))
	{
		return false;
	}

	TestTrue(TEXT("A fresh Space down is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar)));
	TestEqual(TEXT("Armed again"), Processor.GetState(), EMarkingMenuInputState::Armed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputDisabledHighlightCancelsTest, "Editor.MarkingMenus.Input.DisabledHighlightCancels", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputDisabledHighlightCancelsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	if (!Fixture.HoldToEngaged(*this))
	{
		return false;
	}

	TestTrue(TEXT("Mouse move is consumed"), Processor.ProcessMouseMove(MakeMouseMove(FVector2f(140.0f, 100.0f))));
	TestTrue(TEXT("Space up is consumed"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::SpaceBar)));
	Processor.ProcessTick();
	TestEqual(TEXT("Off did not run"), Fixture.OffCount, 0);
	TestEqual(TEXT("Up did not run"), Fixture.UpCount, 0);
	TestEqual(TEXT("Idle after the release"), Processor.GetState(), EMarkingMenuInputState::Idle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputCanExecuteRecheckedBeforeExecuteTest, "Editor.MarkingMenus.Input.CanExecuteRecheckedBeforeExecute", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputCanExecuteRecheckedBeforeExecuteTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	const FVector2f EastPosition(140.0f, 100.0f);

	Fixture.bOffEnabled = true;
	if (!Fixture.HoldToEngaged(*this))
	{
		return false;
	}
	TestTrue(TEXT("Mouse move is consumed"), Processor.ProcessMouseMove(MakeMouseMove(EastPosition)));
	TestTrue(TEXT("Space up is consumed"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::SpaceBar)));
	Fixture.bOffEnabled = false;
	Processor.ProcessTick();
	TestEqual(TEXT("Off did not run after its CanExecute turned false"), Fixture.OffCount, 0);

	// Shows that Off was selectable and queued, so the zero above came from the re-check.
	Fixture.bOffEnabled = true;
	if (!Fixture.HoldToEngaged(*this))
	{
		return false;
	}
	TestTrue(TEXT("Control: mouse move is consumed"), Processor.ProcessMouseMove(MakeMouseMove(EastPosition)));
	TestTrue(TEXT("Control: Space up is consumed"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::SpaceBar)));
	Processor.ProcessTick();
	TestEqual(TEXT("Control: Off runs while its CanExecute stays true"), Fixture.OffCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputMouseEventsPassThroughWhenIdleTest, "Editor.MarkingMenus.Input.MouseEventsPassThroughWhenIdle", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputMouseEventsPassThroughWhenIdleTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	const FVector2f Position(120.0f, 100.0f);

	TestFalse(TEXT("Mouse move passes through"), Processor.ProcessMouseMove(MakeMouseMove(Position)));
	TestFalse(TEXT("Mouse button down passes through"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::LeftMouseButton, Position)));
	TestFalse(TEXT("Mouse wheel passes through"), Processor.ProcessMouseWheel(InputTest_MakeMouseWheel(Position)));
	TestEqual(TEXT("Still Idle"), Processor.GetState(), EMarkingMenuInputState::Idle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputOtherKeyUpPassesThroughWhileEngagedTest, "Editor.MarkingMenus.Input.OtherKeyUpPassesThroughWhileEngaged", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputOtherKeyUpPassesThroughWhileEngagedTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	if (!Fixture.HoldToEngaged(*this))
	{
		return false;
	}

	TestFalse(TEXT("Left Shift up passes through"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::LeftShift)));
	TestEqual(TEXT("Still Engaged"), Processor.GetState(), EMarkingMenuInputState::Engaged);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputHeldKeyRepeatDoesNotAbortArmTest, "Editor.MarkingMenus.Input.HeldKeyRepeatDoesNotAbortArm", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputHeldKeyRepeatDoesNotAbortArmTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;

	TestTrue(TEXT("Space down is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar)));
	TestFalse(TEXT("W repeat passes through"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::W, true)));
	TestEqual(TEXT("Still Armed"), Processor.GetState(), EMarkingMenuInputState::Armed);
	TestEqual(TEXT("No replayed key down"), Host.ReplayedDowns.Num(), 0);

	Host.CurrentTime = 0.2;
	Processor.ProcessTick();
	TestEqual(TEXT("Engaged after the hold delay"), Processor.GetState(), EMarkingMenuInputState::Engaged);
	TestEqual(TEXT("Overlay shown once"), Host.ShowCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputMouseTriggerOpensOnHeldKeyClickTest, "Editor.MarkingMenus.Input.MouseTriggerOpensOnHeldKeyClick", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputMouseTriggerOpensOnHeldKeyClickTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;
	Fixture.RegisterMouseTrigger();

	TestFalse(TEXT("F9 down passes through"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::F9)));
	TestEqual(TEXT("Still Idle"), Processor.GetState(), EMarkingMenuInputState::Idle);
	TestTrue(TEXT("Left press is consumed"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::LeftMouseButton, FVector2f(100.0f, 100.0f))));
	TestEqual(TEXT("Engaged at the press"), Processor.GetState(), EMarkingMenuInputState::Engaged);
	TestEqual(TEXT("The press ignores its own button"), Host.LastIgnoredButton, EKeys::LeftMouseButton);
	TestEqual(TEXT("Overlay shown once"), Host.ShowCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputMouseTriggerReleaseOnSlotExecutesNextTickTest, "Editor.MarkingMenus.Input.MouseTriggerReleaseOnSlotExecutesNextTick", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputMouseTriggerReleaseOnSlotExecutesNextTickTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	Fixture.RegisterMouseTrigger();
	if (!Fixture.ClickToEngaged(*this))
	{
		return false;
	}

	const FVector2f NorthPosition(100.0f, 60.0f);
	TestTrue(TEXT("Mouse move is consumed"), Processor.ProcessMouseMove(MakeMouseMove(NorthPosition)));
	TestTrue(TEXT("Left button release is consumed"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::LeftMouseButton, NorthPosition)));
	TestEqual(TEXT("Idle after the release"), Processor.GetState(), EMarkingMenuInputState::Idle);
	TestEqual(TEXT("Up has not run inside the input callback"), Fixture.UpCount, 0);

	Processor.ProcessTick();
	TestEqual(TEXT("Up ran on the next tick"), Fixture.UpCount, 1);
	TestFalse(TEXT("The later F9 up passes through"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::F9)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputMouseTriggerSlowReleaseInCenterCancelsTest, "Editor.MarkingMenus.Input.MouseTriggerSlowReleaseInCenterCancels", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputMouseTriggerSlowReleaseInCenterCancelsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;
	Fixture.RegisterMouseTrigger();
	if (!Fixture.ClickToEngaged(*this))
	{
		return false;
	}

	Host.CurrentTime = 0.3;
	Processor.ProcessTick();
	TestTrue(TEXT("Left button release is consumed"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::LeftMouseButton, FVector2f(100.0f, 100.0f))));
	TestEqual(TEXT("Idle after the release"), Processor.GetState(), EMarkingMenuInputState::Idle);
	TestEqual(TEXT("Overlay hidden once"), Host.HideCount, 1);

	Processor.ProcessTick();
	TestEqual(TEXT("Up did not run"), Fixture.UpCount, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputMouseTriggerNeedsHeldKeyTest, "Editor.MarkingMenus.Input.MouseTriggerNeedsHeldKey", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputMouseTriggerNeedsHeldKeyTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	Fixture.RegisterMouseTrigger();
	const FVector2f CenterPosition(100.0f, 100.0f);

	TestFalse(TEXT("No key held: the left press passes through"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::LeftMouseButton, CenterPosition)));
	TestEqual(TEXT("No key held: still Idle"), Processor.GetState(), EMarkingMenuInputState::Idle);

	TestFalse(TEXT("F9 down passes through"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::F9)));
	TestFalse(TEXT("F9 up passes through"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::F9)));
	TestEqual(TEXT("Idle after the F9 tap"), Processor.GetState(), EMarkingMenuInputState::Idle);

	TestFalse(TEXT("F9 released: the left press passes through"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::LeftMouseButton, CenterPosition)));
	TestEqual(TEXT("F9 released: still Idle"), Processor.GetState(), EMarkingMenuInputState::Idle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputMouseTriggerRefusedWhenBlockedTest, "Editor.MarkingMenus.Input.MouseTriggerRefusedWhenBlocked", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputMouseTriggerRefusedWhenBlockedTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;
	Fixture.RegisterMouseTrigger();

	const auto ExpectRefused = [this, &Processor](const TCHAR* InCase, const FKey& InButton)
	{
		const FString Case(InCase);
		TestFalse(*(Case + TEXT(": the press passes through")), Processor.ProcessMouseButtonDown(MakeMouseButton(InButton, FVector2f(100.0f, 100.0f))));
		TestEqual(*(Case + TEXT(": still Idle")), Processor.GetState(), EMarkingMenuInputState::Idle);
	};

	TestFalse(TEXT("F9 down passes through"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::F9)));

	Host.bTextEntryFocused = true;
	ExpectRefused(TEXT("Text entry focused"), EKeys::LeftMouseButton);
	Host.bTextEntryFocused = false;

	Host.bModalOrMenuOpen = true;
	ExpectRefused(TEXT("Modal or menu open"), EKeys::LeftMouseButton);
	Host.bModalOrMenuOpen = false;

	Host.bMouseBusy = true;
	ExpectRefused(TEXT("Mouse busy"), EKeys::LeftMouseButton);
	Host.bMouseBusy = false;

	Host.bEnabled = false;
	ExpectRefused(TEXT("Kill switch off"), EKeys::LeftMouseButton);
	Host.bEnabled = true;

	Fixture.Provider->MatchIndex = INDEX_NONE;
	ExpectRefused(TEXT("Provider does not match"), EKeys::LeftMouseButton);
	Fixture.Provider->MatchIndex = 0;

	ExpectRefused(TEXT("Other mouse button"), EKeys::RightMouseButton);

	// Shows that the refusals above came from the condition each one set, not from a broken fixture.
	TestTrue(TEXT("Control: the left press arms when nothing blocks it"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::LeftMouseButton, FVector2f(100.0f, 100.0f))));
	TestEqual(TEXT("Control: Engaged"), Processor.GetState(), EMarkingMenuInputState::Engaged);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputMouseTriggerEscapeDrainsButtonTest, "Editor.MarkingMenus.Input.MouseTriggerEscapeDrainsButton", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputMouseTriggerEscapeDrainsButtonTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	Fixture.RegisterMouseTrigger();
	if (!Fixture.ClickToEngaged(*this))
	{
		return false;
	}

	TestTrue(TEXT("Escape is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::Escape)));
	TestEqual(TEXT("Draining after Escape"), Processor.GetState(), EMarkingMenuInputState::Draining);
	TestTrue(TEXT("Left button release is swallowed"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::LeftMouseButton, FVector2f(100.0f, 100.0f))));
	TestEqual(TEXT("Idle after the drained release"), Processor.GetState(), EMarkingMenuInputState::Idle);
	TestFalse(TEXT("F9 up passes through"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::F9)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputMouseTriggerKeyReleaseKeepsMenuOpenTest, "Editor.MarkingMenus.Input.MouseTriggerKeyReleaseKeepsMenuOpen", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputMouseTriggerKeyReleaseKeepsMenuOpenTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	Fixture.RegisterMouseTrigger();
	if (!Fixture.ClickToEngaged(*this))
	{
		return false;
	}

	TestFalse(TEXT("F9 up passes through"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::F9)));
	TestEqual(TEXT("Still Engaged"), Processor.GetState(), EMarkingMenuInputState::Engaged);

	const FVector2f NorthPosition(100.0f, 60.0f);
	TestTrue(TEXT("Mouse move is consumed"), Processor.ProcessMouseMove(MakeMouseMove(NorthPosition)));
	TestTrue(TEXT("Left button release is consumed"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::LeftMouseButton, NorthPosition)));
	Processor.ProcessTick();
	TestEqual(TEXT("Up ran on the next tick"), Fixture.UpCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputModifierKeyDoesNotReplaceHeldKeyTest, "Editor.MarkingMenus.Input.ModifierKeyDoesNotReplaceHeldKey", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputModifierKeyDoesNotReplaceHeldKeyTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	Fixture.RegisterMouseTrigger();

	TestFalse(TEXT("F9 down passes through"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::F9)));
	TestFalse(TEXT("Left Shift down passes through"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::LeftShift)));
	TestFalse(TEXT("Left Shift up passes through"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::LeftShift)));
	TestTrue(TEXT("A left press without modifiers is consumed"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::LeftMouseButton, FVector2f(100.0f, 100.0f))));
	TestEqual(TEXT("Engaged at the press"), Processor.GetState(), EMarkingMenuInputState::Engaged);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputDeactivationClearsHeldKeyTest, "Editor.MarkingMenus.Input.DeactivationClearsHeldKey", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputDeactivationClearsHeldKeyTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;
	Fixture.RegisterMouseTrigger();

	TestFalse(TEXT("F9 down passes through"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::F9)));
	Host.bApplicationActive = false;
	Processor.ProcessTick();
	Host.bApplicationActive = true;
	TestFalse(TEXT("After deactivation the left press passes through"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::LeftMouseButton, FVector2f(100.0f, 100.0f))));
	TestEqual(TEXT("Still Idle"), Processor.GetState(), EMarkingMenuInputState::Idle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputClickSelectDrainsInEitherReleaseOrderTest, "Editor.MarkingMenus.Input.ClickSelectDrainsInEitherReleaseOrder", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputClickSelectDrainsInEitherReleaseOrderTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	if (!Fixture.HoldToEngaged(*this))
	{
		return false;
	}

	const FVector2f NorthPosition(100.0f, 60.0f);
	TestTrue(TEXT("Mouse move is consumed"), Processor.ProcessMouseMove(MakeMouseMove(NorthPosition)));
	TestTrue(TEXT("Left click is consumed"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::LeftMouseButton, NorthPosition)));
	if (!TestEqual(TEXT("Draining after the click"), Processor.GetState(), EMarkingMenuInputState::Draining))
	{
		return false;
	}

	TestTrue(TEXT("Space up is consumed"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::SpaceBar)));
	TestEqual(TEXT("Still Draining while the left button is down"), Processor.GetState(), EMarkingMenuInputState::Draining);
	TestTrue(TEXT("Left button release is consumed"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::LeftMouseButton, NorthPosition)));
	TestEqual(TEXT("Idle after both releases"), Processor.GetState(), EMarkingMenuInputState::Idle);

	Processor.ProcessTick();
	TestEqual(TEXT("Up ran on the next tick"), Fixture.UpCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputMouseTriggerQuickClickStaysOpenTest, "Editor.MarkingMenus.Input.MouseTriggerQuickClickStaysOpen", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputMouseTriggerQuickClickStaysOpenTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;
	Fixture.RegisterMouseTrigger();
	if (!InputTest_QuickClickToFallback(Fixture, *this))
	{
		return false;
	}

	TestEqual(TEXT("Still Engaged"), Processor.GetState(), EMarkingMenuInputState::Engaged);
	TestEqual(TEXT("Overlay not hidden"), Host.HideCount, 0);

	Host.CurrentTime = 0.25;
	Processor.ProcessTick();
	const TSharedPtr<const FMarkingMenuViewState> ViewState = Host.ShownViewState;
	if (!ViewState.IsValid())
	{
		AddError(TEXT("No view state was passed to the overlay."));
		return false;
	}
	TestTrue(TEXT("Menu is drawn after the hold delay"), ViewState->bMenuVisible);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputClickFallbackClickSelectsTest, "Editor.MarkingMenus.Input.ClickFallbackClickSelects", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputClickFallbackClickSelectsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	Fixture.RegisterMouseTrigger();
	if (!InputTest_QuickClickToFallback(Fixture, *this))
	{
		return false;
	}

	const FVector2f NorthPosition(100.0f, 60.0f);
	TestTrue(TEXT("Mouse move is consumed"), Processor.ProcessMouseMove(MakeMouseMove(NorthPosition)));
	TestTrue(TEXT("Left press is consumed"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::LeftMouseButton, NorthPosition)));
	TestEqual(TEXT("Draining after the click"), Processor.GetState(), EMarkingMenuInputState::Draining);

	TestTrue(TEXT("Left release is consumed"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::LeftMouseButton, NorthPosition)));
	TestEqual(TEXT("Idle after the release"), Processor.GetState(), EMarkingMenuInputState::Idle);

	Processor.ProcessTick();
	TestEqual(TEXT("Up ran on the next tick"), Fixture.UpCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputClickFallbackClickInCenterCancelsTest, "Editor.MarkingMenus.Input.ClickFallbackClickInCenterCancels", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputClickFallbackClickInCenterCancelsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;
	Fixture.RegisterMouseTrigger();
	if (!InputTest_QuickClickToFallback(Fixture, *this))
	{
		return false;
	}

	const FVector2f CenterPosition(100.0f, 100.0f);
	TestTrue(TEXT("Left press is consumed"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::LeftMouseButton, CenterPosition)));
	TestEqual(TEXT("Overlay hidden once"), Host.HideCount, 1);

	TestTrue(TEXT("Left release is consumed"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::LeftMouseButton, CenterPosition)));
	TestEqual(TEXT("Idle after the release"), Processor.GetState(), EMarkingMenuInputState::Idle);

	Processor.ProcessTick();
	TestEqual(TEXT("Up did not run"), Fixture.UpCount, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputClickFallbackEscapeCancelsTest, "Editor.MarkingMenus.Input.ClickFallbackEscapeCancels", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputClickFallbackEscapeCancelsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;
	Fixture.RegisterMouseTrigger();
	if (!InputTest_QuickClickToFallback(Fixture, *this))
	{
		return false;
	}

	TestTrue(TEXT("Escape is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::Escape)));
	TestEqual(TEXT("Idle, nothing is owed a swallowed release"), Processor.GetState(), EMarkingMenuInputState::Idle);
	TestEqual(TEXT("Overlay hidden once"), Host.HideCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputClickFallbackIgnoresKeyReleaseTest, "Editor.MarkingMenus.Input.ClickFallbackIgnoresKeyRelease", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputClickFallbackIgnoresKeyReleaseTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	Fixture.RegisterMouseTrigger();
	if (!InputTest_QuickClickToFallback(Fixture, *this))
	{
		return false;
	}

	TestFalse(TEXT("F9 up passes through"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::F9)));
	TestEqual(TEXT("Still Engaged"), Processor.GetState(), EMarkingMenuInputState::Engaged);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputMovedQuickReleaseCancelsTest, "Editor.MarkingMenus.Input.MovedQuickReleaseCancels", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputMovedQuickReleaseCancelsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;
	Fixture.RegisterMouseTrigger();
	if (!Fixture.ClickToEngaged(*this))
	{
		return false;
	}

	// 20 units out: past the dead zone, inside the selection radius, so nothing is selectable.
	const FVector2f MovedPosition(100.0f, 80.0f);
	TestTrue(TEXT("Mouse move is consumed"), Processor.ProcessMouseMove(MakeMouseMove(MovedPosition)));

	Host.CurrentTime = 0.1;
	TestTrue(TEXT("Left release is consumed"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::LeftMouseButton, MovedPosition)));
	TestEqual(TEXT("Idle after the release"), Processor.GetState(), EMarkingMenuInputState::Idle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputClickInCenterCancelsWhileHoldingTest, "Editor.MarkingMenus.Input.ClickInCenterCancelsWhileHolding", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputClickInCenterCancelsWhileHoldingTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;
	if (!Fixture.HoldToEngaged(*this))
	{
		return false;
	}

	const FVector2f CenterPosition(100.0f, 100.0f);
	TestTrue(TEXT("Left press is consumed"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::LeftMouseButton, CenterPosition)));
	TestEqual(TEXT("Draining after the click"), Processor.GetState(), EMarkingMenuInputState::Draining);
	TestEqual(TEXT("Overlay hidden once"), Host.HideCount, 1);

	TestTrue(TEXT("Left release is consumed"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::LeftMouseButton, CenterPosition)));
	TestTrue(TEXT("Space up is consumed"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::SpaceBar)));
	TestEqual(TEXT("Idle after both releases"), Processor.GetState(), EMarkingMenuInputState::Idle);

	Processor.ProcessTick();
	TestEqual(TEXT("Up did not run"), Fixture.UpCount, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputSharedKeySwitchFromArmedTest, "Editor.MarkingMenus.Input.SharedKeySwitchFromArmed", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputSharedKeySwitchFromArmedTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;
	Fixture.RegisterSharedTrigger();

	TestTrue(TEXT("Space down is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar)));
	TestEqual(TEXT("Armed after Space down"), Processor.GetState(), EMarkingMenuInputState::Armed);
	TestTrue(TEXT("Right press is consumed"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::RightMouseButton, FVector2f(100.0f, 100.0f))));
	TestEqual(TEXT("Engaged at the press"), Processor.GetState(), EMarkingMenuInputState::Engaged);
	TestEqual(TEXT("Overlay shown once"), Host.ShowCount, 1);
	TestEqual(TEXT("Space down is not replayed"), Host.ReplayedDowns.Num(), 0);

	const TSharedPtr<const FMarkingMenuViewState> ViewState = Host.ShownViewState;
	if (!ViewState.IsValid())
	{
		AddError(TEXT("No view state was passed to the overlay."));
		return false;
	}
	TestFalse(TEXT("The Space menu was never drawn, so the switched menu waits for the hold delay"), ViewState->bMenuVisible);

	const FVector2f NorthPosition(100.0f, 60.0f);
	TestTrue(TEXT("Mouse move is consumed"), Processor.ProcessMouseMove(MakeMouseMove(NorthPosition)));
	TestTrue(TEXT("Right release is consumed"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::RightMouseButton, NorthPosition)));
	TestEqual(TEXT("Draining while Space is still down"), Processor.GetState(), EMarkingMenuInputState::Draining);

	TestTrue(TEXT("Space up is consumed"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::SpaceBar)));
	TestEqual(TEXT("Idle after the drained key up"), Processor.GetState(), EMarkingMenuInputState::Idle);

	Processor.ProcessTick();
	TestEqual(TEXT("Shared ran on the next tick"), Fixture.SharedCount, 1);
	TestEqual(TEXT("Up did not run"), Fixture.UpCount, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputSharedKeySwitchFromEngagedTest, "Editor.MarkingMenus.Input.SharedKeySwitchFromEngaged", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputSharedKeySwitchFromEngagedTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;
	Fixture.RegisterSharedTrigger();
	if (!Fixture.HoldToEngaged(*this))
	{
		return false;
	}

	TestTrue(TEXT("Right press is consumed"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::RightMouseButton, FVector2f(100.0f, 100.0f))));
	TestEqual(TEXT("Engaged after the switch"), Processor.GetState(), EMarkingMenuInputState::Engaged);
	TestEqual(TEXT("The Space menu was hidden once"), Host.HideCount, 1);
	TestEqual(TEXT("Overlay shown for each menu"), Host.ShowCount, 2);

	const TSharedPtr<const FMarkingMenuViewState> ViewState = Host.ShownViewState;
	if (!ViewState.IsValid())
	{
		AddError(TEXT("No view state was passed to the overlay."));
		return false;
	}
	TestTrue(TEXT("The menu that replaced a drawn menu is drawn at once"), ViewState->bMenuVisible);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputSharedKeyRepickWhileDrainingTest, "Editor.MarkingMenus.Input.SharedKeyRepickWhileDraining", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputSharedKeyRepickWhileDrainingTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;
	Fixture.RegisterSharedTrigger();

	const FVector2f CenterPosition(100.0f, 100.0f);
	const FVector2f NorthPosition(100.0f, 60.0f);
	TestTrue(TEXT("Space down is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar)));
	TestTrue(TEXT("Right press is consumed"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::RightMouseButton, CenterPosition)));
	TestTrue(TEXT("Mouse move is consumed"), Processor.ProcessMouseMove(MakeMouseMove(NorthPosition)));
	TestTrue(TEXT("Right release is consumed"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::RightMouseButton, NorthPosition)));
	if (!TestEqual(TEXT("Draining while Space is still down"), Processor.GetState(), EMarkingMenuInputState::Draining))
	{
		return false;
	}

	// A frame passes before the next press, and the pending action holds only one pick at a time.
	Processor.ProcessTick();
	TestEqual(TEXT("The first pick ran on the next tick"), Fixture.SharedCount, 1);

	TestTrue(TEXT("Second right press is consumed"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::RightMouseButton, CenterPosition)));
	TestEqual(TEXT("Engaged again"), Processor.GetState(), EMarkingMenuInputState::Engaged);
	TestEqual(TEXT("Overlay shown for each pick"), Host.ShowCount, 2);

	TestTrue(TEXT("Second mouse move is consumed"), Processor.ProcessMouseMove(MakeMouseMove(NorthPosition)));
	TestTrue(TEXT("Second right release is consumed"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::RightMouseButton, NorthPosition)));
	TestEqual(TEXT("Draining again while Space is still down"), Processor.GetState(), EMarkingMenuInputState::Draining);

	TestTrue(TEXT("Space up is consumed"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::SpaceBar)));
	TestEqual(TEXT("Idle after the drained key up"), Processor.GetState(), EMarkingMenuInputState::Idle);

	Processor.ProcessTick();
	TestEqual(TEXT("Shared ran once per pick"), Fixture.SharedCount, 2);
	TestEqual(TEXT("Up did not run"), Fixture.UpCount, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputNoSwitchWhileSlotHighlightedTest, "Editor.MarkingMenus.Input.NoSwitchWhileSlotHighlighted", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputNoSwitchWhileSlotHighlightedTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;
	Fixture.RegisterSharedTrigger();
	if (!Fixture.HoldToEngaged(*this))
	{
		return false;
	}

	const FVector2f NorthPosition(100.0f, 60.0f);
	TestTrue(TEXT("Mouse move is consumed"), Processor.ProcessMouseMove(MakeMouseMove(NorthPosition)));
	TestTrue(TEXT("Right press is consumed"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::RightMouseButton, NorthPosition)));
	TestEqual(TEXT("Still Engaged"), Processor.GetState(), EMarkingMenuInputState::Engaged);
	TestEqual(TEXT("Overlay shown once"), Host.ShowCount, 1);

	TestTrue(TEXT("Space up is consumed"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::SpaceBar)));
	Processor.ProcessTick();
	TestEqual(TEXT("Up ran on the next tick"), Fixture.UpCount, 1);
	TestEqual(TEXT("Shared did not run"), Fixture.SharedCount, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputSwitchedMenuKeyReleaseKeepsMenuOpenTest, "Editor.MarkingMenus.Input.SwitchedMenuKeyReleaseKeepsMenuOpen", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputSwitchedMenuKeyReleaseKeepsMenuOpenTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	Fixture.RegisterSharedTrigger();

	TestTrue(TEXT("Space down is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar)));
	TestTrue(TEXT("Right press is consumed"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::RightMouseButton, FVector2f(100.0f, 100.0f))));
	if (!TestEqual(TEXT("Engaged after the switch"), Processor.GetState(), EMarkingMenuInputState::Engaged))
	{
		return false;
	}

	TestTrue(TEXT("Space up is consumed"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::SpaceBar)));
	TestEqual(TEXT("Still Engaged after Space up"), Processor.GetState(), EMarkingMenuInputState::Engaged);

	const FVector2f NorthPosition(100.0f, 60.0f);
	TestTrue(TEXT("Mouse move is consumed"), Processor.ProcessMouseMove(MakeMouseMove(NorthPosition)));
	TestTrue(TEXT("Right release is consumed"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::RightMouseButton, NorthPosition)));
	TestEqual(TEXT("Idle after the release"), Processor.GetState(), EMarkingMenuInputState::Idle);

	Processor.ProcessTick();
	TestEqual(TEXT("Shared ran on the next tick"), Fixture.SharedCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputSharedTriggerNoMatchStillAbortsTest, "Editor.MarkingMenus.Input.SharedTriggerNoMatchStillAborts", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputSharedTriggerNoMatchStillAbortsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;

	// "T" must still match so that Space arms; only "S" goes through a provider that matches nothing.
	const TSharedRef<FTestContextProvider> NoMatchProvider = MakeShared<FTestContextProvider>();
	NoMatchProvider->MatchIndex = INDEX_NONE;
	Fixture.Registry->RegisterContextProvider(InputTestNoMatchProviderName, NoMatchProvider, 0, InputTestOwnerName);
	Fixture.RegisterSharedTrigger(InputTestNoMatchProviderName);

	TestTrue(TEXT("Space down is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar)));
	TestFalse(TEXT("Right press passes through"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::RightMouseButton, FVector2f(100.0f, 100.0f))));
	TestEqual(TEXT("Idle after the aborted arm"), Processor.GetState(), EMarkingMenuInputState::Idle);
	if (TestEqual(TEXT("One replayed key down"), Host.ReplayedDowns.Num(), 1))
	{
		TestEqual(TEXT("Replayed key down is Space"), Host.ReplayedDowns[0].GetKey(), EKeys::SpaceBar);
	}
	return true;
}

namespace UE::MarkingMenus::Tests::Input
{
	/** Customization of the fixture menu that moves "Up" from N to S. Fields are set one by one because USTRUCTs are not brace-initialized. */
	static FMarkingMenuCustomization InputTest_MakeUpToSouthCustomization()
	{
		FMarkingMenuEntryOverride Override;
		Override.EntryName = "Up";
		Override.Slot = EMarkingMenuSlot::S;

		FMarkingMenuCustomization Customization;
		Customization.MenuName = InputTestMenuName;
		Customization.Overrides.Add(Override);
		return Customization;
	}

	/** The label shown in InSlot as a name, or NAME_None when the slot is empty. */
	static FName InputTest_GetSlotLabelName(const FMarkingMenuViewState& InViewState, EMarkingMenuSlot InSlot)
	{
		const TOptional<FMarkingMenuViewItem>& Item = InViewState.Slots[static_cast<int32>(InSlot)];
		return Item.IsSet() ? FName(*Item.GetValue().Label.ToString()) : NAME_None;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputCustomizationAppliesOnOpenTest, "Editor.MarkingMenus.Input.CustomizationAppliesOnOpen", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputCustomizationAppliesOnOpenTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	Fixture.Host->MenuCustomizations.Add(InputTest_MakeUpToSouthCustomization());
	if (!Fixture.HoldToEngaged(*this))
	{
		return false;
	}

	const TSharedPtr<const FMarkingMenuViewState> ViewState = Fixture.Host->ShownViewState;
	if (!ViewState.IsValid())
	{
		AddError(TEXT("No view state was passed to the overlay."));
		return false;
	}
	TestEqual(TEXT("Up is in S"), InputTest_GetSlotLabelName(*ViewState, EMarkingMenuSlot::S), FName("Up"));
	TestFalse(TEXT("N is empty"), ViewState->Slots[static_cast<int32>(EMarkingMenuSlot::N)].IsSet());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputCustomizationEditAppliesOnNextOpenTest, "Editor.MarkingMenus.Input.CustomizationEditAppliesOnNextOpen", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputCustomizationEditAppliesOnNextOpenTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;
	if (!Fixture.HoldToEngaged(*this))
	{
		return false;
	}

	const TSharedPtr<const FMarkingMenuViewState> FirstViewState = Host.ShownViewState;
	if (!FirstViewState.IsValid())
	{
		AddError(TEXT("No view state was passed to the overlay for the first open."));
		return false;
	}
	TestEqual(TEXT("Before the edit, Up is in N"), InputTest_GetSlotLabelName(*FirstViewState, EMarkingMenuSlot::N), FName("Up"));

	TestTrue(TEXT("Escape is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::Escape)));
	TestTrue(TEXT("Space up is consumed"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::SpaceBar)));
	TestEqual(TEXT("Idle after cancelling"), Processor.GetState(), EMarkingMenuInputState::Idle);

	Host.MenuCustomizations.Add(InputTest_MakeUpToSouthCustomization());
	if (!Fixture.HoldToEngaged(*this))
	{
		return false;
	}

	const TSharedPtr<const FMarkingMenuViewState> SecondViewState = Host.ShownViewState;
	if (!SecondViewState.IsValid())
	{
		AddError(TEXT("No view state was passed to the overlay for the second open."));
		return false;
	}
	TestEqual(TEXT("After the edit, Up is in S"), InputTest_GetSlotLabelName(*SecondViewState, EMarkingMenuSlot::S), FName("Up"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputDisabledTriggerPassesThroughTest, "Editor.MarkingMenus.Input.DisabledTriggerPassesThrough", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputDisabledTriggerPassesThroughTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FMarkingMenuTriggerOverride& Override = Fixture.Host->TriggerOverrides.AddDefaulted_GetRef();
	Override.TriggerName = "T";
	Override.bEnabled = false;

	TestFalse(TEXT("Space down passes through"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar)));
	TestEqual(TEXT("Still Idle"), Processor.GetState(), EMarkingMenuInputState::Idle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputTriggerInputOverrideArmsTest, "Editor.MarkingMenus.Input.TriggerInputOverrideArms", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputTriggerInputOverrideArmsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FMarkingMenuTriggerOverride& Override = Fixture.Host->TriggerOverrides.AddDefaulted_GetRef();
	Override.TriggerName = "T";
	Override.bOverrideInput = true;
	Override.Chord = FInputChord(EKeys::F);
	Override.MouseButton = EKeys::Invalid;

	TestFalse(TEXT("Space down passes through"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar)));
	TestEqual(TEXT("Still Idle after Space"), Processor.GetState(), EMarkingMenuInputState::Idle);

	TestTrue(TEXT("F down is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::F)));
	TestEqual(TEXT("Armed after F down"), Processor.GetState(), EMarkingMenuInputState::Armed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputCustomMenuArmsWithUserEntriesOnlyTest, "Editor.MarkingMenus.Input.CustomMenuArmsWithUserEntriesOnly", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputCustomMenuArmsWithUserEntriesOnlyTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	const FName CustomMenuName("MarkingMenusTest.Input.CustomMenuArmsWithUserEntriesOnly");
	const FScopedTestMenu CustomMenu(CustomMenuName, [](UToolMenu& InMenu)
	{
		InMenu.AddSection("Main").AddSeparator("Separator");
	});

	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;
	Fixture.RegisterTrigger("C", FMarkingMenuTestCommands::Get().AltTrigger, CustomMenuName, EMarkingMenuTapBehavior::PassThrough);

	FMarkingMenuUserEntry Entry;
	Entry.Name = "Mine";
	Entry.Slot = EMarkingMenuSlot::N;
	Entry.ActionType = EMarkingMenuUserActionType::Python;
	Entry.Script = TEXT("print(1)");
	FMarkingMenuCustomization& Customization = Host.MenuCustomizations.AddDefaulted_GetRef();
	Customization.MenuName = CustomMenuName;
	Customization.UserEntries.Add(Entry);

	TestFalse(TEXT("F8 down passes through when the menu is not custom"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::F8)));
	TestEqual(TEXT("Idle when the menu is not custom"), Processor.GetState(), EMarkingMenuInputState::Idle);

	Host.CustomMenuNames.Add(CustomMenuName);
	TestTrue(TEXT("F8 down is consumed when the menu is custom"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::F8)));
	TestEqual(TEXT("Armed when the menu is custom"), Processor.GetState(), EMarkingMenuInputState::Armed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputAbortedArmKeepsKeyForMouseTriggerTest, "Editor.MarkingMenus.Input.AbortedArmKeepsKeyForMouseTrigger", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputAbortedArmKeepsKeyForMouseTriggerTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;
	Fixture.RegisterSharedTrigger();
	const FVector2f CenterPosition(100.0f, 100.0f);

	TestTrue(TEXT("Space down is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::SpaceBar)));
	TestEqual(TEXT("Armed after Space down"), Processor.GetState(), EMarkingMenuInputState::Armed);

	// No trigger pairs Space with the left button, so the click cancels the arm and Space reaches its own binding.
	TestFalse(TEXT("Left press passes through"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::LeftMouseButton, CenterPosition)));
	TestFalse(TEXT("Left release passes through"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::LeftMouseButton, CenterPosition)));
	TestEqual(TEXT("Idle after the aborted arm"), Processor.GetState(), EMarkingMenuInputState::Idle);
	TestEqual(TEXT("Space down was replayed"), Host.ReplayedDowns.Num(), 1);

	TestTrue(TEXT("Right press with Space still held is consumed"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::RightMouseButton, CenterPosition)));
	TestEqual(TEXT("Engaged at the right press"), Processor.GetState(), EMarkingMenuInputState::Engaged);

	const FVector2f NorthPosition(100.0f, 60.0f);
	TestTrue(TEXT("Mouse move is consumed"), Processor.ProcessMouseMove(MakeMouseMove(NorthPosition)));
	TestTrue(TEXT("Right release is consumed"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::RightMouseButton, NorthPosition)));
	Processor.ProcessTick();
	TestEqual(TEXT("The Space+RMB menu's entry ran"), Fixture.SharedCount, 1);
	TestFalse(TEXT("The later Space up passes through"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::SpaceBar)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputKeyPressedWhileBlockedIsNotHeldTest, "Editor.MarkingMenus.Input.KeyPressedWhileBlockedIsNotHeld", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputKeyPressedWhileBlockedIsNotHeldTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	FInputTestFixture Fixture;
	FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
	FFakeInputHost& Host = *Fixture.Host;
	Fixture.RegisterMouseTrigger();
	const FVector2f CenterPosition(100.0f, 100.0f);

	// The busy mouse stands for a right-button fly that F9 is pressed during.
	Host.bMouseBusy = true;
	TestFalse(TEXT("F9 down passes through while the mouse is busy"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::F9)));
	Host.bMouseBusy = false;

	TestFalse(TEXT("The left press with F9 still held passes through"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::LeftMouseButton, CenterPosition)));
	TestEqual(TEXT("Still Idle"), Processor.GetState(), EMarkingMenuInputState::Idle);
	TestEqual(TEXT("Menu never shown"), Host.ShowCount, 0);
	TestFalse(TEXT("The left release passes through"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::LeftMouseButton, CenterPosition)));
	TestFalse(TEXT("F9 up passes through"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::F9)));

	// Shows that the refusal came from the busy mouse at the key press, not from a broken fixture.
	TestFalse(TEXT("Control: F9 down passes through"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::F9)));
	TestTrue(TEXT("Control: the left press opens the menu"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::LeftMouseButton, CenterPosition)));
	TestEqual(TEXT("Control: Engaged"), Processor.GetState(), EMarkingMenuInputState::Engaged);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputConsumedOtherButtonReleaseIsDrainedTest, "Editor.MarkingMenus.Input.ConsumedOtherButtonReleaseIsDrained", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputConsumedOtherButtonReleaseIsDrainedTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	const FVector2f NorthPosition(100.0f, 60.0f);
	{
		FInputTestFixture Fixture;
		FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
		if (!Fixture.HoldToEngaged(*this))
		{
			return false;
		}

		TestTrue(TEXT("Key: mouse move is consumed"), Processor.ProcessMouseMove(MakeMouseMove(NorthPosition)));
		TestTrue(TEXT("Key: right press is consumed"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::RightMouseButton, NorthPosition)));
		TestTrue(TEXT("Key: Space up is consumed"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::SpaceBar)));
		TestEqual(TEXT("Key: Draining while the right button is down"), Processor.GetState(), EMarkingMenuInputState::Draining);
		TestTrue(TEXT("Key: right release is consumed"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::RightMouseButton, NorthPosition)));
		TestEqual(TEXT("Key: Idle after the drained release"), Processor.GetState(), EMarkingMenuInputState::Idle);

		Processor.ProcessTick();
		TestEqual(TEXT("Key: Up ran"), Fixture.UpCount, 1);
		TestFalse(TEXT("Key: a fresh left press passes through"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::LeftMouseButton, NorthPosition)));
		TestFalse(TEXT("Key: its release passes through"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::LeftMouseButton, NorthPosition)));
	}
	{
		FInputTestFixture Fixture;
		FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
		Fixture.RegisterMouseTrigger();
		if (!Fixture.ClickToEngaged(*this))
		{
			return false;
		}

		TestTrue(TEXT("Button: mouse move is consumed"), Processor.ProcessMouseMove(MakeMouseMove(NorthPosition)));
		TestTrue(TEXT("Button: right press is consumed"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::RightMouseButton, NorthPosition)));
		TestTrue(TEXT("Button: left release is consumed"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::LeftMouseButton, NorthPosition)));
		TestEqual(TEXT("Button: Draining while the right button is down"), Processor.GetState(), EMarkingMenuInputState::Draining);
		TestTrue(TEXT("Button: right release is consumed"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::RightMouseButton, NorthPosition)));
		TestEqual(TEXT("Button: Idle after the drained release"), Processor.GetState(), EMarkingMenuInputState::Idle);

		Processor.ProcessTick();
		TestEqual(TEXT("Button: Up ran"), Fixture.UpCount, 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuInputCancelKeepsOtherButtonDrainedTest, "Editor.MarkingMenus.Input.CancelKeepsOtherButtonDrained", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenuInputCancelKeepsOtherButtonDrainedTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::Tests;
	using namespace UE::MarkingMenus::Tests::Input;
	const FVector2f CenterPosition(100.0f, 100.0f);
	{
		FInputTestFixture Fixture;
		FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
		if (!Fixture.HoldToEngaged(*this))
		{
			return false;
		}

		TestTrue(TEXT("Escape: right press is consumed"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::RightMouseButton, CenterPosition)));
		TestTrue(TEXT("Escape: Escape is consumed"), Processor.ProcessKeyDown(MakeKeyEvent(EKeys::Escape)));
		TestTrue(TEXT("Escape: Space up is consumed"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::SpaceBar)));
		TestEqual(TEXT("Escape: still Draining while the right button is down"), Processor.GetState(), EMarkingMenuInputState::Draining);
		TestTrue(TEXT("Escape: right release is consumed"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::RightMouseButton, CenterPosition)));
		TestEqual(TEXT("Escape: Idle after the drained release"), Processor.GetState(), EMarkingMenuInputState::Idle);
	}
	{
		FInputTestFixture Fixture;
		FMarkingMenuInputProcessor& Processor = *Fixture.Processor;
		FFakeInputHost& Host = *Fixture.Host;
		if (!Fixture.HoldToEngaged(*this))
		{
			return false;
		}

		TestTrue(TEXT("Window: right press is consumed"), Processor.ProcessMouseButtonDown(MakeMouseButton(EKeys::RightMouseButton, CenterPosition)));
		Host.Window.Reset();
		Processor.ProcessTick();
		TestEqual(TEXT("Window: Draining after the window closed"), Processor.GetState(), EMarkingMenuInputState::Draining);
		TestTrue(TEXT("Window: Space up is consumed"), Processor.ProcessKeyUp(MakeKeyEvent(EKeys::SpaceBar)));
		TestEqual(TEXT("Window: still Draining while the right button is down"), Processor.GetState(), EMarkingMenuInputState::Draining);
		TestTrue(TEXT("Window: right release is consumed"), Processor.ProcessMouseButtonUp(MakeMouseButton(EKeys::RightMouseButton, CenterPosition)));
		TestEqual(TEXT("Window: Idle after the drained release"), Processor.GetState(), EMarkingMenuInputState::Idle);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
