// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Set.h"
#include "Framework/Commands/Commands.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Framework/Commands/UICommandList.h"
#include "IMarkingMenuContextProvider.h"
#include "Input/Events.h"
#include "Input/MarkingMenuInputHost.h"
#include "InputCoreTypes.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenuTypes.h"
#include "Math/Vector2D.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Tests/ScopedConfigRestore.h"
#include "UObject/NameTypes.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/MarkingMenuViewState.h"

class SWindow;
class UToolMenu;
class UTransactor;
class UTransBuffer;
struct FToolMenuContext;

namespace UE::MarkingMenus::Tests
{
	/** Commands used by tests as rebindable trigger and entry commands. */
	class FMarkingMenuTestCommands : public TCommands<FMarkingMenuTestCommands>
	{
	public:
		FMarkingMenuTestCommands();

		virtual void RegisterCommands() override;

		TSharedPtr<FUICommandInfo> Trigger;
		TSharedPtr<FUICommandInfo> AltTrigger;

		/** Chord source for key+mouse triggers in tests; its key is free of every other test trigger. */
		TSharedPtr<FUICommandInfo> MouseTrigger;

		TSharedPtr<FUICommandInfo> EntryCommand;
	};

	/** Registers FMarkingMenuTestCommands for its lifetime unless an outer scope already registered them. */
	struct FScopedTestCommands
	{
		FScopedTestCommands();
		~FScopedTestCommands();

		FScopedTestCommands(const FScopedTestCommands&) = delete;
		FScopedTestCommands& operator=(const FScopedTestCommands&) = delete;

	private:
		bool bDidRegister = false;
	};

	/** Provider with a fixed match result and an optional command list for PopulateContext. */
	class FTestContextProvider : public IMarkingMenuContextProvider
	{
	public:
		virtual int32 Match(const FMarkingMenuInvocation& InInvocation) const override;
		virtual void PopulateContext(const FMarkingMenuInvocation& InInvocation, FToolMenuContext& OutContext) const override;
		virtual bool PopulatePreviewContext(FToolMenuContext& OutContext) const override;

		int32 MatchIndex = 0;
		TSharedPtr<FUICommandList> CommandList;

		/** What PopulatePreviewContext returns. When true it also appends CommandList, if set. */
		bool bHasPreviewContext = false;
	};

	/**
	 * Lets a test edit the real UMarkingMenuUserSettings CDO safely. The user's preferences, ini and registered custom
	 * triggers are restored when it goes out of scope, and the undo history the test records goes to a private buffer,
	 * so it neither reaches the user's undo stack nor undoes one of the user's own edits. Check IsValid first: without
	 * GEditor there is no undo buffer to swap and the test should skip.
	 */
	struct FScopedMarkingMenuSettingsSandbox
	{
		FScopedMarkingMenuSettingsSandbox();
		~FScopedMarkingMenuSettingsSandbox();

		FScopedMarkingMenuSettingsSandbox(const FScopedMarkingMenuSettingsSandbox&) = delete;
		FScopedMarkingMenuSettingsSandbox& operator=(const FScopedMarkingMenuSettingsSandbox&) = delete;

		/** False when GEditor is not available. */
		bool IsValid() const;

		/** The number of transactions in the private undo buffer. */
		int32 GetUndoCount() const;

	private:
		// Declared first so it is destroyed last, after the editor has its own undo buffer back.
		TOptional<FScopedConfigRestore> ConfigRestore;
		TStrongObjectPtr<UTransBuffer> UndoBuffer;
		TStrongObjectPtr<UTransactor> PreviousTransactor;
	};

	/** Registers a ToolMenus menu for its lifetime. */
	struct FScopedTestMenu
	{
		/** Registers InMenuName and lets InPopulate add its sections and entries. */
		FScopedTestMenu(FName InMenuName, TFunctionRef<void(UToolMenu&)> InPopulate);
		~FScopedTestMenu();

		FScopedTestMenu(const FScopedTestMenu&) = delete;
		FScopedTestMenu& operator=(const FScopedTestMenu&) = delete;

		/** The result is an unrooted transient object; only use it within the current test. */
		UToolMenu* Generate(const FToolMenuContext& InContext) const;

	private:
		FName MenuName;
	};

	/** Registers triggers with IMarkingMenusModule for its lifetime, under the owner MarkingMenusTest.Triggers. Trigger names must start with MarkingMenusTest. */
	struct FScopedTestTriggers
	{
		explicit FScopedTestTriggers(TConstArrayView<FMarkingMenuTrigger> InTriggers);
		~FScopedTestTriggers();

		FScopedTestTriggers(const FScopedTestTriggers&) = delete;
		FScopedTestTriggers& operator=(const FScopedTestTriggers&) = delete;
	};

	/** A key-less trigger that opens InMenuName, for tests that only need the trigger to exist in the module's list. */
	FMarkingMenuTrigger MakeTestMenuTrigger(FName InName, FName InMenuName, const FText& InDisplayName);

	/** Scriptable input host: tests set the public fields, and the host records replays and overlay calls. */
	class FFakeInputHost : public IMarkingMenuInputHost
	{
	public:
		FFakeInputHost();

		//~ Begin IMarkingMenuInputHost
		virtual double GetCurrentTime() const override;
		virtual bool IsMarkingMenuEnabled() const override;
		virtual FMarkingMenuInputSettings GetInputSettings() const override;
		virtual const FMarkingMenuCustomization* FindMenuCustomization(FName InMenuName) const override;
		virtual const FMarkingMenuTriggerOverride* FindTriggerOverride(FName InTriggerName) const override;
		virtual bool IsCustomMenu(FName InMenuName) const override;
		virtual bool IsTextEntryFocused() const override;
		virtual bool IsModalOrMenuOpen() const override;
		/** Returns bMouseBusy and only records InIgnoredButton in LastIgnoredButton, so tests decide directly whether the mouse counts as busy. */
		virtual bool IsMouseBusy(const FKey& InIgnoredButton) const override;
		virtual bool IsApplicationActive() const override;
		virtual FVector2f GetCursorScreenPosition() const override;
		virtual FMarkingMenuInvocation MakeInvocation(const FVector2f& InScreenPosition) const override;
		virtual void ReplayKeyDown(const FKeyEvent& InKeyEvent) override;
		virtual void ShowMenuOverlay(const TSharedRef<SWindow>& InWindow, const TSharedRef<const FMarkingMenuViewState>& InViewState) override;
		virtual void HideMenuOverlay() override;
		//~ End IMarkingMenuInputHost

		double CurrentTime = 0.0;
		bool bEnabled = true;
		FMarkingMenuInputSettings Settings;

		/** Searched in order; the first customization with a matching MenuName wins. */
		TArray<FMarkingMenuCustomization> MenuCustomizations;

		/** Searched in order; the first override with a matching TriggerName wins. */
		TArray<FMarkingMenuTriggerOverride> TriggerOverrides;

		/** Menus IsCustomMenu reports as custom. */
		TArray<FName> CustomMenuNames;

		bool bTextEntryFocused = false;
		bool bModalOrMenuOpen = false;
		bool bMouseBusy = false;

		/** The button the processor last asked IsMouseBusy to ignore; Slate has already recorded a press as down by then. */
		mutable FKey LastIgnoredButton = EKeys::Invalid;
		bool bApplicationActive = true;
		FVector2f CursorPosition = FVector2f::ZeroVector;
		float DPIScale = 1.0f;

		/** A new window. This is its only strong reference (invocations and overlay calls keep none), so resetting it destroys the window. */
		TSharedPtr<SWindow> Window;

		TArray<FKeyEvent> ReplayedDowns;
		int32 ShowCount = 0;
		int32 HideCount = 0;
		TSharedPtr<const FMarkingMenuViewState> ShownViewState;

		/** Called from inside ReplayKeyDown after the event is recorded, to test re-entrancy. */
		TFunction<void()> OnReplay;
	};

	FKeyEvent MakeKeyEvent(FKey InKey, bool bInIsRepeat = false, const FModifierKeysState& InModifiers = FModifierKeysState());

	/** A mouse move to InScreenPosition with no button pressed. */
	FPointerEvent MakeMouseMove(const FVector2f& InScreenPosition);

	/** A press or release of InButton at InScreenPosition. PressedButtons holds InButton, as it does for a press. */
	FPointerEvent MakeMouseButton(FKey InButton, const FVector2f& InScreenPosition);
}

#endif // WITH_DEV_AUTOMATION_TESTS
