// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Commands/UIAction.h"
#include "GenericPlatform/ICursor.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "MarkingMenuTypes.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "ToolMenu.h"
#include "UObject/NameTypes.h"
#include "UObject/StrongObjectPtr.h"

class FMarkingMenuRegistry;
class FMarkingMenuSession;
class FSlateApplication;
class IMarkingMenuInputHost;
struct FInputChord;
struct FMarkingMenuItem;

/** Where the input processor is in a trigger gesture. */
enum class EMarkingMenuInputState : uint8
{
	/** No menu is open or pending. The key of a key+mouse trigger may be held, waiting for its mouse press. */
	Idle,

	/**
	 * A key-only trigger's key-down is withheld while it is still unknown whether this is a tap or a hold.
	 * Key+mouse triggers skip this state: their press already shows the intent, so they engage at once. A mouse
	 * press here can switch to a key+mouse trigger on the same key, and the withheld key-down is then dropped.
	 */
	Armed,

	/**
	 * The menu is open and owns mouse input and key presses. Releasing the driving input commits it: the key of a
	 * key-only trigger, or the mouse button of a key+mouse trigger. Releases of keys the menu did not withhold pass
	 * through, so keys pressed before the menu opened never get stuck.
	 */
	Engaged,

	/**
	 * The menu closed while inputs it consumed are still down; their releases are swallowed. While the withheld trigger
	 * key is still down and no mouse release is owed, a mouse press can open a key+mouse trigger on that key again.
	 */
	Draining
};

/**
 * Slate input preprocessor that turns trigger input into marking menus, and runs the chosen entry on the next tick.
 * A key-only trigger's key-down is withheld while deciding between a tap and a hold: a tap replays it, and a hold or
 * a flick opens the menu. A key+mouse trigger's key passes through so that its own binding still runs; a matching
 * mouse press while that key is held opens the menu. When a key-only and a key+mouse trigger share a key, the key is
 * withheld as for any key-only trigger, and a matching mouse press switches to the key+mouse menu, so the key's own
 * action never runs. All Slate and editor access goes through IMarkingMenuInputHost, except menu generation, which
 * BeginSession does directly through UToolMenus.
 */
class FMarkingMenuInputProcessor : public IInputProcessor
{
public:
	FMarkingMenuInputProcessor(TSharedRef<IMarkingMenuInputHost> InHost, TSharedRef<const FMarkingMenuRegistry> InRegistry);
	virtual ~FMarkingMenuInputProcessor();

	/**
	 * Input entry points. Each returns true when the event is consumed. While the processor is replaying a
	 * withheld key through the host, every one of them returns false and changes nothing.
	 */
	bool ProcessKeyDown(const FKeyEvent& InKeyEvent);
	bool ProcessKeyUp(const FKeyEvent& InKeyEvent);
	bool ProcessMouseMove(const FPointerEvent& InMouseEvent);
	bool ProcessMouseButtonDown(const FPointerEvent& InMouseEvent);
	bool ProcessMouseButtonUp(const FPointerEvent& InMouseEvent);
	bool ProcessMouseWheel(const FPointerEvent& InWheelEvent);

	/** Runs the entry selected since the last tick, then applies the time-driven transitions. */
	void ProcessTick();

	EMarkingMenuInputState GetState() const;

	//~ Begin IInputProcessor
	virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override;
	virtual bool HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override;
	virtual bool HandleKeyUpEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override;
	virtual bool HandleMouseMoveEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override;
	virtual bool HandleMouseButtonDownEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override;
	virtual bool HandleMouseButtonUpEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override;
	virtual bool HandleMouseButtonDoubleClickEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override;
	virtual bool HandleMouseWheelOrGestureEvent(FSlateApplication& SlateApp, const FPointerEvent& InWheelEvent, const FPointerEvent* InGestureEvent) override;
	virtual const TCHAR* GetDebugName() const override;
	//~ End IInputProcessor

private:
	/** True when the kill switch, text focus, an open modal or menu, or a busy mouse (ignoring InTriggeringButton) forbids arming. */
	bool IsArmingBlocked(const FKey& InTriggeringButton) const;

	/** Arms a key-only trigger when nothing blocks it and its menu is non-empty; returns whether it armed. */
	bool TryArm(const FKeyEvent& InKeyEvent);

	/**
	 * Engages the key+mouse trigger for HeldKey and the pressed button when nothing blocks it and its menu is non-empty.
	 * Returns whether the press is consumed.
	 */
	bool TryArmMouse(const FPointerEvent& InMouseEvent);

	/**
	 * Engages the key+mouse trigger for the withheld ArmedKey and the pressed button when nothing blocks it and its menu
	 * is non-empty, from Armed, Engaged or Draining. It replaces the session of ArmedKey if one is open, and a menu that
	 * replaces a drawn menu is drawn at once. The withheld key-down is dropped instead of replayed, and ArmedKey keeps
	 * its owed release. Returns whether it switched; when it does not, nothing changes.
	 */
	bool TrySwitchToMouseTrigger(const FPointerEvent& InMouseEvent);

	/**
	 * Finds the best trigger for the chord and button, generates its menu and starts a session on it. Returns false,
	 * changing nothing, when no session can start: no window, no matching trigger, or an empty menu. The caller sets
	 * the state. bInStartVisual skips the hold delay, for a menu that replaces one already drawn.
	 */
	bool BeginSession(const FInputChord& InChord, const FKey& InMouseButton, FMarkingMenuInvocation InInvocation, bool bInStartVisual = false);

	/** Gives up on the arm and replays the withheld key-down, so the input that interrupted it behaves normally. */
	void AbortArm();

	/** Shows the overlay on the invocation window. Cancels through DrainOrReset when that window is gone. */
	void Engage();

	/** Hides the overlay and ends the session. The caller sets the next state. */
	void CloseMenu();

	/**
	 * Picks the state after the menu closed: Draining while ArmedKey or InHeldButton is still down, so their releases
	 * never reach the widgets under the menu, otherwise Idle.
	 */
	void DrainOrReset(const FKey& InHeldButton);

	/**
	 * Ends the session and forgets the trigger and its inputs. The pending action survives so it still runs on the
	 * next tick, and HeldKey survives so a key that is still held can open another menu with the next click.
	 */
	void ResetToIdle();

	void QueueAction(const FMarkingMenuItem& InItem);
	void RunPendingAction();
	void TickArmed(double InNow);
	void TickEngaged(double InNow);

	TSharedRef<IMarkingMenuInputHost> Host;
	TSharedRef<const FMarkingMenuRegistry> Registry;

	EMarkingMenuInputState State = EMarkingMenuInputState::Idle;

	/** Set exactly while Armed or Engaged. */
	TUniquePtr<FMarkingMenuSession> Session;

	FMarkingMenuTrigger ArmedTrigger;
	FKeyEvent WithheldKeyDown;

	/**
	 * The trigger key whose key-down was withheld; kept through Draining so its key-up can be swallowed. It stays set
	 * after a switch to a key+mouse trigger on the same key, where its release commits nothing. Invalid for key+mouse
	 * triggers engaged from Idle, whose key-down was let through and so is owed no swallowed release.
	 */
	FKey ArmedKey = EKeys::Invalid;

	/**
	 * Mouse button whose press the menu consumed; its release is swallowed in Draining. While Engaged it records a
	 * consumed press of a button other than the one driving or selecting, until that button's release.
	 */
	FKey DrainMouseButton = EKeys::Invalid;

	/**
	 * The mouse button whose release commits a key+mouse menu. Invalid for key-only menus, and after a quick click
	 * released it without a selection (click fallback: the menu stays open and clicks decide).
	 */
	FKey DrivingButton = EKeys::Invalid;

	/**
	 * The most recent non-repeat, non-modifier key-down the processor let through, until its release: the key that a
	 * mouse press pairs with to match a key+mouse trigger. Modifiers are skipped because the chord takes them from the
	 * mouse event, so pressing Shift while holding W keeps W. A key pressed while arming is blocked clears it, and a
	 * withheld trigger key sets it when an aborted arm replays it.
	 */
	FKey HeldKey = EKeys::Invalid;

	double ArmTime = 0.0;
	double HoldDelaySeconds = 0.0;

	TOptional<FUIAction> PendingAction;
	FName PendingEntryName;

	/** The action's FToolMenuContext copy only roots its context objects through this menu, so it must outlive the session. */
	TStrongObjectPtr<UToolMenu> PendingMenu;

	/** True while the host replays a withheld key, so the replayed events are not handled a second time. */
	bool bIsReplaying = false;
};
