// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Input/MarkingMenuInputProcessor.h"

#include "Framework/Commands/InputChord.h"
#include "GenericPlatform/GenericApplication.h"
#include "IMarkingMenuContextProvider.h"
#include "Input/MarkingMenuInputHost.h"
#include "Input/MarkingMenuSession.h"
#include "Layout/WidgetPath.h"
#include "Logging/LogMacros.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenuLayout.h"
#include "MarkingMenusLog.h"
#include "Math/Vector2D.h"
#include "Registry/MarkingMenuRegistry.h"
#include "Templates/Function.h"
#include "Templates/UnrealTemplate.h"
#include "ToolMenu.h"
#include "ToolMenuContext.h"
#include "ToolMenus.h"
#include "UObject/NameTypes.h"

namespace UE::MarkingMenus::Private::InputProcessor
{
	/** Read per call so a settings edit applies the next time a menu or submenu opens. */
	static FMarkingMenuLayout InputProcessor_ResolveMenuLayout(IMarkingMenuInputHost& InHost, const UToolMenu& InMenu)
	{
		const FName MenuName = InMenu.GetMenuName();
		return ResolveLayout(InMenu, InHost.FindMenuCustomization(MenuName), InHost.IsCustomMenu(MenuName));
	}
}

FMarkingMenuInputProcessor::FMarkingMenuInputProcessor(TSharedRef<IMarkingMenuInputHost> InHost, TSharedRef<const FMarkingMenuRegistry> InRegistry)
	: Host(MoveTemp(InHost))
	, Registry(MoveTemp(InRegistry))
{
}

FMarkingMenuInputProcessor::~FMarkingMenuInputProcessor() = default;

bool FMarkingMenuInputProcessor::ProcessKeyDown(const FKeyEvent& InKeyEvent)
{
	if (bIsReplaying)
	{
		return false;
	}

	const FKey Key = InKeyEvent.GetKey();

	// Key+mouse menus own no key, and Slate reports unmapped keys as Invalid, so an Invalid ArmedKey must match nothing.
	const bool bIsArmedKey = ArmedKey.IsValid() && Key == ArmedKey;

	bool bConsumed = false;
	switch (State)
	{
	case EMarkingMenuInputState::Idle:
		bConsumed = TryArm(InKeyEvent);
		break;

	case EMarkingMenuInputState::Armed:
		if (bIsArmedKey)
		{
			bConsumed = true;
		}
		else if (!InKeyEvent.IsRepeat())
		{
			// A repeat comes from a key held since before the trigger, not new input, so it must not end the arm.
			AbortArm();
		}
		break;

	case EMarkingMenuInputState::Engaged:
		if (Key == EKeys::Escape)
		{
			// A key-only menu has no driving button, so a consumed press of another button is the release still owed.
			CloseMenu();
			DrainOrReset(DrivingButton.IsValid() ? DrivingButton : DrainMouseButton);
		}
		bConsumed = true;
		break;

	case EMarkingMenuInputState::Draining:
		if (!bIsArmedKey)
		{
			break;
		}
		if (InKeyEvent.IsRepeat())
		{
			bConsumed = true;
			break;
		}
		// A fresh press means the release went somewhere else; start over rather than swallow this press.
		ResetToIdle();
		bConsumed = TryArm(InKeyEvent);
		break;
	}

	// A consumed key already belongs to a menu. A key+mouse trigger's key is one that reached its own binding, the way
	// W selects Translate on press and can still open a menu with the next click. A key pressed while arming is blocked,
	// such as W during a right-button fly, belongs to that other input and must not pair with a later click.
	if (!bConsumed && !InKeyEvent.IsRepeat() && !Key.IsModifierKey())
	{
		HeldKey = IsArmingBlocked(EKeys::Invalid) ? EKeys::Invalid : Key;
	}
	return bConsumed;
}

bool FMarkingMenuInputProcessor::ProcessKeyUp(const FKeyEvent& InKeyEvent)
{
	if (bIsReplaying)
	{
		return false;
	}

	const FKey Key = InKeyEvent.GetKey();
	if (Key == HeldKey)
	{
		HeldKey = EKeys::Invalid;
	}

	const bool bIsArmedKey = ArmedKey.IsValid() && Key == ArmedKey;
	switch (State)
	{
	case EMarkingMenuInputState::Idle:
		return false;

	case EMarkingMenuInputState::Armed:
		if (bIsArmedKey)
		{
			// Leave Armed before replaying so anything the replayed key triggers sees a consistent processor.
			const FKeyEvent WithheldDown = WithheldKeyDown;
			const EMarkingMenuTapBehavior TapBehavior = ArmedTrigger.TapBehavior;
			ResetToIdle();
			if (TapBehavior == EMarkingMenuTapBehavior::Consume)
			{
				return true;
			}

			// The real key-up follows the replayed down instead of a replayed up. A replayed up would run a second
			// nested preprocess, which applies input preprocessors registered by the key's handler while Slate is
			// still iterating the preprocessor list for this event.
			TGuardValue<bool> ReplayGuard(bIsReplaying, true);
			Host->ReplayKeyDown(WithheldDown);
			return false;
		}
		return false;

	case EMarkingMenuInputState::Engaged:
		if (bIsArmedKey)
		{
			// A key+mouse menu commits on its button, so releasing the key only settles the release it owed.
			if (ArmedTrigger.MouseButton.IsValid())
			{
				ArmedKey = EKeys::Invalid;
				return true;
			}

			if (const FMarkingMenuItem* Item = Session->GetSelectableItem())
			{
				QueueAction(*Item);
			}
			CloseMenu();

			// This is the trigger key's own release, so only a consumed press of another mouse button is still owed one.
			ArmedKey = EKeys::Invalid;
			DrainOrReset(DrainMouseButton);
			return true;
		}
		// Other keys may have been pressed before the arm; swallowing their release would leave them stuck down.
		return false;

	case EMarkingMenuInputState::Draining:
		if (bIsArmedKey)
		{
			ArmedKey = EKeys::Invalid;
			if (!DrainMouseButton.IsValid())
			{
				ResetToIdle();
			}
			return true;
		}
		return false;
	}

	return false;
}

bool FMarkingMenuInputProcessor::ProcessMouseMove(const FPointerEvent& InMouseEvent)
{
	if (bIsReplaying)
	{
		return false;
	}

	const FVector2f& ScreenPosition = InMouseEvent.GetScreenSpacePosition();
	switch (State)
	{
	case EMarkingMenuInputState::Armed:
		Session->UpdateCursor(ScreenPosition, Host->GetCurrentTime());
		if (Session->HasLeftDeadZone())
		{
			Engage();
		}
		return true;

	case EMarkingMenuInputState::Engaged:
		Session->UpdateCursor(ScreenPosition, Host->GetCurrentTime());
		return true;

	case EMarkingMenuInputState::Idle:
	case EMarkingMenuInputState::Draining:
		return false;
	}

	return false;
}

bool FMarkingMenuInputProcessor::ProcessMouseButtonDown(const FPointerEvent& InMouseEvent)
{
	if (bIsReplaying)
	{
		return false;
	}

	switch (State)
	{
	case EMarkingMenuInputState::Idle:
		return TryArmMouse(InMouseEvent);

	case EMarkingMenuInputState::Armed:
		if (TrySwitchToMouseTrigger(InMouseEvent))
		{
			return true;
		}
		AbortArm();
		return false;

	case EMarkingMenuInputState::Engaged:
		// A button-driven menu commits on that button's release, so a click must not select as well. The swallowed
		// press owes a swallowed release, or the release would reach widgets that never saw the press.
		if (DrivingButton.IsValid())
		{
			DrainMouseButton = InMouseEvent.GetEffectingButton();
			return true;
		}

		// A highlighted entry means the user is choosing in this menu, so the press must not replace it.
		if (Session->GetSelectableItem() == nullptr && TrySwitchToMouseTrigger(InMouseEvent))
		{
			return true;
		}

		if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
		{
			// One click rule: a click selects what is highlighted, and a click on nothing cancels.
			if (const FMarkingMenuItem* Item = Session->GetSelectableItem())
			{
				QueueAction(*Item);
			}
			CloseMenu();
			DrainOrReset(EKeys::LeftMouseButton);
			return true;
		}

		DrainMouseButton = InMouseEvent.GetEffectingButton();
		return true;

	case EMarkingMenuInputState::Draining:
		// The trigger key is still held, so a key+mouse trigger on it can open again, the way W+click repeats while W is held.
		return !DrainMouseButton.IsValid() && TrySwitchToMouseTrigger(InMouseEvent);
	}

	return false;
}

bool FMarkingMenuInputProcessor::ProcessMouseButtonUp(const FPointerEvent& InMouseEvent)
{
	if (bIsReplaying)
	{
		return false;
	}

	switch (State)
	{
	case EMarkingMenuInputState::Engaged:
		if (DrivingButton.IsValid() && InMouseEvent.GetEffectingButton() == DrivingButton)
		{
			const FMarkingMenuItem* Item = Session->GetSelectableItem();

			// A quick press and release without moving is a click, not a cancelled gesture: keep the menu open for the
			// next click. The button's release is spent, so no driving button remains.
			if (Item == nullptr && Host->GetCurrentTime() - ArmTime < HoldDelaySeconds && !Session->HasLeftDeadZone())
			{
				DrivingButton = EKeys::Invalid;
				return true;
			}

			if (Item != nullptr)
			{
				QueueAction(*Item);
			}
			CloseMenu();

			// A trigger key still held from a switch, and a consumed press of another button, owe their releases, which
			// must not reach the widgets under the menu.
			DrainOrReset(DrainMouseButton);
		}
		else if (DrainMouseButton.IsValid() && InMouseEvent.GetEffectingButton() == DrainMouseButton)
		{
			DrainMouseButton = EKeys::Invalid;
		}
		return true;

	case EMarkingMenuInputState::Draining:
		if (DrainMouseButton.IsValid() && InMouseEvent.GetEffectingButton() == DrainMouseButton)
		{
			DrainMouseButton = EKeys::Invalid;
			if (!ArmedKey.IsValid())
			{
				ResetToIdle();
			}
			return true;
		}
		return false;

	case EMarkingMenuInputState::Idle:
	case EMarkingMenuInputState::Armed:
		return false;
	}

	return false;
}

bool FMarkingMenuInputProcessor::ProcessMouseWheel(const FPointerEvent& InWheelEvent)
{
	if (bIsReplaying)
	{
		return false;
	}

	return State == EMarkingMenuInputState::Engaged;
}

void FMarkingMenuInputProcessor::ProcessTick()
{
	if (bIsReplaying)
	{
		return;
	}

	RunPendingAction();

	if (!Host->IsApplicationActive())
	{
		// The releases will go to another application, so nothing in progress can complete or drain, and a held key's
		// release never arrives. This runs while Idle too, or W+click would still open a menu after an Alt-Tab.
		HeldKey = EKeys::Invalid;
		if (State == EMarkingMenuInputState::Engaged)
		{
			CloseMenu();
		}
		if (State != EMarkingMenuInputState::Idle)
		{
			ResetToIdle();
		}
		return;
	}

	if (State == EMarkingMenuInputState::Idle)
	{
		return;
	}

	const double Now = Host->GetCurrentTime();
	if (State == EMarkingMenuInputState::Armed)
	{
		TickArmed(Now);
	}
	else if (State == EMarkingMenuInputState::Engaged)
	{
		TickEngaged(Now);
	}
}

EMarkingMenuInputState FMarkingMenuInputProcessor::GetState() const
{
	return State;
}

void FMarkingMenuInputProcessor::Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor)
{
	ProcessTick();
}

bool FMarkingMenuInputProcessor::HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent)
{
	return ProcessKeyDown(InKeyEvent);
}

bool FMarkingMenuInputProcessor::HandleKeyUpEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent)
{
	return ProcessKeyUp(InKeyEvent);
}

bool FMarkingMenuInputProcessor::HandleMouseMoveEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent)
{
	return ProcessMouseMove(MouseEvent);
}

bool FMarkingMenuInputProcessor::HandleMouseButtonDownEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent)
{
	return ProcessMouseButtonDown(MouseEvent);
}

bool FMarkingMenuInputProcessor::HandleMouseButtonUpEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent)
{
	return ProcessMouseButtonUp(MouseEvent);
}

bool FMarkingMenuInputProcessor::HandleMouseButtonDoubleClickEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent)
{
	// Slate sends the second press of a double click as a double-click event instead of a button down.
	return ProcessMouseButtonDown(MouseEvent);
}

bool FMarkingMenuInputProcessor::HandleMouseWheelOrGestureEvent(FSlateApplication& SlateApp, const FPointerEvent& InWheelEvent, const FPointerEvent* InGestureEvent)
{
	return ProcessMouseWheel(InWheelEvent);
}

const TCHAR* FMarkingMenuInputProcessor::GetDebugName() const
{
	return TEXT("MarkingMenus");
}

bool FMarkingMenuInputProcessor::IsArmingBlocked(const FKey& InTriggeringButton) const
{
	return !Host->IsMarkingMenuEnabled()
		|| Host->IsTextEntryFocused()
		|| Host->IsModalOrMenuOpen()
		|| Host->IsMouseBusy(InTriggeringButton);
}

bool FMarkingMenuInputProcessor::TryArm(const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.IsRepeat() || IsArmingBlocked(EKeys::Invalid))
	{
		return false;
	}

	const FInputChord Chord(InKeyEvent.GetKey(), EModifierKey::FromBools(InKeyEvent.IsControlDown(), InKeyEvent.IsAltDown(), InKeyEvent.IsShiftDown(), InKeyEvent.IsCommandDown()));
	if (!BeginSession(Chord, EKeys::Invalid, Host->MakeInvocation(Host->GetCursorScreenPosition())))
	{
		return false;
	}

	WithheldKeyDown = InKeyEvent;
	ArmedKey = InKeyEvent.GetKey();
	DrainMouseButton = EKeys::Invalid;
	State = EMarkingMenuInputState::Armed;
	return true;
}

bool FMarkingMenuInputProcessor::TryArmMouse(const FPointerEvent& InMouseEvent)
{
	const FKey MouseButton = InMouseEvent.GetEffectingButton();

	// An Invalid button would match the key-only triggers, whose MouseButton is Invalid.
	if (!MouseButton.IsValid() || !HeldKey.IsValid() || IsArmingBlocked(MouseButton))
	{
		return false;
	}

	const FInputChord Chord(HeldKey, EModifierKey::FromBools(InMouseEvent.IsControlDown(), InMouseEvent.IsAltDown(), InMouseEvent.IsShiftDown(), InMouseEvent.IsCommandDown()));
	if (!BeginSession(Chord, MouseButton, Host->MakeInvocation(InMouseEvent.GetScreenSpacePosition())))
	{
		return false;
	}

	DrivingButton = MouseButton;
	ArmedKey = EKeys::Invalid;
	Engage();
	return true;
}

bool FMarkingMenuInputProcessor::TrySwitchToMouseTrigger(const FPointerEvent& InMouseEvent)
{
	const FKey MouseButton = InMouseEvent.GetEffectingButton();

	// An Invalid button would match the key-only trigger whose session this replaces.
	if (!MouseButton.IsValid() || !ArmedKey.IsValid() || IsArmingBlocked(MouseButton))
	{
		return false;
	}

	const bool bWasEngaged = State == EMarkingMenuInputState::Engaged;
	const bool bWasVisible = State == EMarkingMenuInputState::Engaged && Session.IsValid() && Session->IsMenuVisible();
	const FInputChord Chord(ArmedKey, EModifierKey::FromBools(InMouseEvent.IsControlDown(), InMouseEvent.IsAltDown(), InMouseEvent.IsShiftDown(), InMouseEvent.IsCommandDown()));
	if (!BeginSession(Chord, MouseButton, Host->MakeInvocation(InMouseEvent.GetScreenSpacePosition()), bWasVisible))
	{
		return false;
	}

	if (bWasEngaged)
	{
		Host->HideMenuOverlay();
	}

	// The key and button together picked this menu, so the key's own action must not run as well.
	DrivingButton = MouseButton;
	WithheldKeyDown = FKeyEvent();
	Engage();
	return true;
}

bool FMarkingMenuInputProcessor::BeginSession(const FInputChord& InChord, const FKey& InMouseButton, FMarkingMenuInvocation InInvocation, bool bInStartVisual)
{
	if (!InInvocation.Window.IsValid())
	{
		return false;
	}

	const TOptional<FMarkingMenuTriggerMatch> Match = Registry->FindBestTrigger(InChord, InMouseButton, InInvocation, [this](FName InTriggerName)
	{
		return Host->FindTriggerOverride(InTriggerName);
	});
	if (!Match.IsSet())
	{
		return false;
	}
	InInvocation.TriggerName = Match->Trigger.Name;

	UToolMenus* ToolMenus = UToolMenus::Get();
	if (ToolMenus == nullptr)
	{
		return false;
	}

	FToolMenuContext MenuContext;
	Match->Provider->PopulateContext(InInvocation, MenuContext);
	UToolMenu* GeneratedMenu = ToolMenus->GenerateMenu(Match->Trigger.MenuName, MenuContext);
	if (GeneratedMenu == nullptr)
	{
		UE_LOGF(LogMarkingMenus, Verbose, "Trigger '%ls' did not arm: menu '%ls' could not be generated.", *Match->Trigger.Name.ToString(), *Match->Trigger.MenuName.ToString());
		return false;
	}

	FMarkingMenuLayout Layout = UE::MarkingMenus::Private::InputProcessor::InputProcessor_ResolveMenuLayout(*Host, *GeneratedMenu);
	if (Layout.IsEmpty())
	{
		UE_LOGF(LogMarkingMenus, Verbose, "Trigger '%ls' did not arm: menu '%ls' has no usable entries.", *Match->Trigger.Name.ToString(), *Match->Trigger.MenuName.ToString());
		return false;
	}

	// FWidgetPath holds strong refs to the window and its widgets; keeping it would stop window-close detection.
	InInvocation.WidgetPath = FWidgetPath();

	const FMarkingMenuInputSettings Settings = Host->GetInputSettings();
	const double Now = Host->GetCurrentTime();
	Session = MakeUnique<FMarkingMenuSession>(InInvocation, GeneratedMenu, MoveTemp(Layout), Settings, Now, bInStartVisual, [HostRef = Host](const UToolMenu& InSubMenu)
	{
		return UE::MarkingMenus::Private::InputProcessor::InputProcessor_ResolveMenuLayout(*HostRef, InSubMenu);
	});
	ArmedTrigger = Match->Trigger;
	ArmTime = Now;
	HoldDelaySeconds = Settings.HoldDelaySeconds;
	return true;
}

void FMarkingMenuInputProcessor::AbortArm()
{
	const FKeyEvent WithheldDown = WithheldKeyDown;
	ResetToIdle();

	// The replayed key reaches its own binding and is still held, like any key let through, so a key+mouse trigger on
	// it can open with the next press. The replay itself is not handled, so it can't record the key.
	const FKey WithheldKey = WithheldDown.GetKey();
	if (WithheldKey.IsValid() && !WithheldKey.IsModifierKey())
	{
		HeldKey = WithheldKey;
	}

	TGuardValue<bool> ReplayGuard(bIsReplaying, true);
	Host->ReplayKeyDown(WithheldDown);
}

void FMarkingMenuInputProcessor::Engage()
{
	// Pinned only for this call so that the processor never keeps a closed window alive.
	const TSharedPtr<SWindow> Window = Session->GetInvocation().Window.Pin();
	if (!Window.IsValid())
	{
		UE_LOGF(LogMarkingMenus, Verbose, "Trigger '%ls' cancelled: its window closed before the menu opened.", *ArmedTrigger.Name.ToString());
		Session.Reset();
		DrainOrReset(DrivingButton);
		return;
	}

	Host->ShowMenuOverlay(Window.ToSharedRef(), Session->GetViewState());
	State = EMarkingMenuInputState::Engaged;
}

void FMarkingMenuInputProcessor::CloseMenu()
{
	Host->HideMenuOverlay();
	Session.Reset();
}

void FMarkingMenuInputProcessor::DrainOrReset(const FKey& InHeldButton)
{
	DrainMouseButton = InHeldButton;
	if (ArmedKey.IsValid() || DrainMouseButton.IsValid())
	{
		State = EMarkingMenuInputState::Draining;
	}
	else
	{
		ResetToIdle();
	}
}

void FMarkingMenuInputProcessor::ResetToIdle()
{
	Session.Reset();
	State = EMarkingMenuInputState::Idle;
	ArmedTrigger = FMarkingMenuTrigger();
	WithheldKeyDown = FKeyEvent();
	ArmedKey = EKeys::Invalid;
	DrainMouseButton = EKeys::Invalid;
	DrivingButton = EKeys::Invalid;
	ArmTime = 0.0;
	HoldDelaySeconds = 0.0;
}

void FMarkingMenuInputProcessor::QueueAction(const FMarkingMenuItem& InItem)
{
	PendingAction = InItem.Action;
	PendingEntryName = InItem.EntryName;
	PendingMenu.Reset(Session != nullptr ? Session->GetGeneratedMenu() : nullptr);
}

void FMarkingMenuInputProcessor::RunPendingAction()
{
	if (!PendingAction.IsSet())
	{
		return;
	}

	// Cleared before running so that an action which pumps a nested Slate loop (a modal dialog) cannot run twice.
	const FUIAction Action = MoveTemp(PendingAction.GetValue());
	const FName EntryName = PendingEntryName;
	const TStrongObjectPtr<UToolMenu> KeepMenuAlive = MoveTemp(PendingMenu);
	PendingAction.Reset();
	PendingEntryName = NAME_None;

	if (Action.CanExecute())
	{
		Action.Execute();
	}
	else
	{
		UE_LOGF(LogMarkingMenus, Verbose, "Marking menu entry '%ls' was not run: it can no longer execute.", *EntryName.ToString());
	}
}

void FMarkingMenuInputProcessor::TickArmed(double InNow)
{
	if (InNow - ArmTime >= HoldDelaySeconds)
	{
		Session->Tick(InNow);
		Engage();
	}
}

void FMarkingMenuInputProcessor::TickEngaged(double InNow)
{
	if (!Session->GetInvocation().Window.IsValid())
	{
		CloseMenu();
		DrainOrReset(DrivingButton.IsValid() ? DrivingButton : DrainMouseButton);
	}
	else
	{
		Session->Tick(InNow);
	}
}
