// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "Subsystems/EngineSubsystem.h"
#include "Templates/SharedPointer.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "UObject/ObjectMacros.h"
#include "WEAsyncResult.h"
#include "WETypes.h"
#include "WESubsystem.generated.h"

#define UE_API WIDGETEXECUTOR_API

class FSubsystemCollectionBase;
class UWorld;

namespace UE::WidgetExecutor::Private
{
	class FHeldInput;
	class FPostSlateTickRunner;
	class FSelectOptionRunner;
}

/**
 * Acts on live Slate widgets: pointer, keyboard, focus and window actions. The plugin's one entry point for C++, Python
 * (unreal.get_engine_subsystem(unreal.WidgetExecutorSubsystem)) and agents (the WidgetExecutor.WidgetExecutorSubsystem
 * toolset). Works in the editor, under -game and in cooked builds, Shipping included, but needs Slate. Game thread only.
 *
 * This subsystem only acts. Locate widgets with the WidgetFinder.WidgetFinderSubsystem toolset first: every Query or
 * WaitForQuery match carries a Ref that these tools take. A Ref goes stale when its widget is destroyed. Query again.
 *
 * The actions that press, click, scroll or drag on a widget check first that the input would reach it, and return
 * Result Refused with the reason otherwise, having sent nothing. Once sent, Result tells Handled from Unhandled,
 * Target says where the input went and Handler what consumed it, so read them before assuming the UI changed.
 *
 * Prefer the tools that press and release in one call (Click, Drag, Scroll, Type, PressKey, AnalogInput with a
 * duration): each leaves input as it found it. The split tools (MouseDown/MouseUp, TouchStart/TouchEnd, KeyDown/KeyUp)
 * are for inspecting what happens between the two halves of an interaction. Release in the same sequence, and call
 * ReleaseHeldInput if a sequence is interrupted. GetInputState lists what is held at any time.
 */
UCLASS(MinimalAPI)
class UWidgetExecutorSubsystem : public UEngineSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:
	DECLARE_DELEGATE_OneParam(FOnInputResolved, const FWidgetExecutorInputResponse& /*Response*/);
	DECLARE_DELEGATE_OneParam(FOnPointerResolved, const FWidgetExecutorPointerResponse& /*Response*/);
	DECLARE_DELEGATE_OneParam(FOnSelectOptionResolved, const FWidgetExecutorSelectOptionResponse& /*Response*/);

	/** The live subsystem, or null before the engine creates it, after teardown, or without Slate. */
	static UE_API UWidgetExecutorSubsystem* Get();

	/**
	 * C++ forms of the tools that complete over later frames, resolving through a delegate rather than an async
	 * result. OnResolved fires exactly once, possibly before the call returns when the request is refused. Each
	 * returns an id for its Cancel function, or INDEX_NONE when already resolved. Cancelling drops the action
	 * without resolving it and releases anything it holds: a cancelled drag lets go of its button where the pointer
	 * is, which the pressed widget may take as a click.
	 */
	UE_API int32 StartClick(const FWidgetExecutorClickRequest& Request, FOnPointerResolved OnResolved);
	UE_API void CancelClick(int32 ClickId);
	UE_API int32 StartDrag(const FWidgetExecutorDragRequest& Request, FOnPointerResolved OnResolved);
	UE_API void CancelDrag(int32 DragId);
	UE_API int32 StartType(const FWidgetExecutorTypeRequest& Request, FOnInputResolved OnResolved);
	UE_API void CancelType(int32 TypeId);
	UE_API int32 StartPressKey(const FWidgetExecutorPressKeyRequest& Request, FOnInputResolved OnResolved);
	UE_API void CancelPressKey(int32 PressKeyId);
	UE_API int32 StartAnalogInput(const FWidgetExecutorAnalogInputRequest& Request, FOnInputResolved OnResolved);
	UE_API void CancelAnalogInput(int32 AnalogInputId);
	UE_API int32 StartSelectOption(const FWidgetExecutorSelectOptionRequest& Request, FOnSelectOptionResolved OnResolved);
	UE_API void CancelSelectOption(int32 SelectOptionId);

	//~ Begin USubsystem
	UE_API virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	UE_API virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	UE_API virtual void Deinitialize() override;
	//~ End USubsystem

	//~ Begin IToolsetProvider
	virtual bool UsesInstanceDispatch() const override
	{
		return true;
	}
	UE_API virtual UObject* ResolveToolDispatchTarget() const override;
	//~ End IToolsetProvider

	/**
	 * Click a widget with a mouse button, optionally double-click, with modifiers held or held down for
	 * DurationSeconds, at a normalized point inside it, or tap it with a finger (bTouch). The press is sent at once
	 * and the release on a later frame, as a mouse does, and the call completes once the button is released. Refused
	 * while that button is already held.
	 * Eg: {"request": {"ref": "q_12"}} or {"request": {"ref": "q_12", "button": "Right", "modifiers": {"bCtrl": true}}}
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Execute"), Category = "WidgetExecutor")
	UE_API UWidgetExecutorPointerAsyncResult* Click(const FWidgetExecutorClickRequest& Request);

	/**
	 * Move the pointer over a widget and leave it there, so tooltips and hover-opened menus can appear. Moves the OS
	 * cursor. Result is usually Unhandled, since widgets react to hover without consuming the move.
	 * Eg: {"request": {"ref": "q_12"}}
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Write"), Category = "WidgetExecutor")
	UE_API FWidgetExecutorPointerResponse Hover(const FWidgetExecutorHoverRequest& Request);

	/**
	 * Send mouse wheel notches over a widget. Whatever scrolls or zooms under that point receives them. GestureDelta
	 * adds a trackpad scroll after the notches, for horizontal scrolling in widgets that handle it: pass ticks 0 to
	 * send the gesture alone.
	 * Eg: {"request": {"ref": "q_12", "ticks": -5}} or {"request": {"ref": "q_12", "ticks": 0, "gestureDelta": {"x": 40, "y": 0}}}
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Execute"), Category = "WidgetExecutor")
	UE_API FWidgetExecutorPointerResponse Scroll(const FWidgetExecutorScrollRequest& Request);

	/**
	 * Drag from one widget and drop on another, or drag a widget by itself by MoveBy pixels (EndRef None), eg: a
	 * splitter, slider or graph node. Use Button Right or Middle to pan graph panels, Waypoints to bend the path, and
	 * bTouch to swipe with a finger. Moves one step per frame and completes after the drop, so targets that appear
	 * once a drag starts (eg: dock zones) can receive it. PressDurationSeconds, TravelDurationSeconds and
	 * ReleaseDurationSeconds time the hold before moving, the move and the hold before the drop. Target is the
	 * pressed widget, Handler usually the drop target.
	 * Eg: {"request": {"startRef": "q_12", "endRef": "q_20"}} or {"request": {"startRef": "q_12", "moveBy": {"x": 80, "y": 0}}}
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Execute"), Category = "WidgetExecutor")
	UE_API UWidgetExecutorPointerAsyncResult* Drag(const FWidgetExecutorDragRequest& Request);

	/**
	 * Type text into a widget, focusing it first, and optionally press Enter after. Appends to existing text.
	 * Completes on the next frame, so fields a widget only reveals on focus (eg: a spin box's) are ready for the text.
	 * Eg: {"request": {"ref": "q_12", "text": "hello", "bSubmit": true}}
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Execute"), Category = "WidgetExecutor")
	UE_API UWidgetExecutorInputAsyncResult* Type(const FWidgetExecutorTypeRequest& Request);

	/**
	 * Press and release a key (eg: "Escape", "Ctrl+A", "Gamepad_DPad_Down"), optionally held for DurationSeconds or
	 * with auto-repeats. It goes to whatever has focus, or to the widget Ref names, which is focused first. The press
	 * is sent on the next frame and the release on a later one, as a keyboard does, and the call completes once the
	 * key is released. Only BackSpace, Tab, Enter and Escape send a character, so use Type to enter text. In CommonUI
	 * menus a gamepad key press is what switches the UI to gamepad mode, stick input alone does not.
	 * Eg: {"request": {"key": "Ctrl+A"}} or {"request": {"ref": "q_12", "key": "Enter"}}
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Execute"), Category = "WidgetExecutor")
	UE_API UWidgetExecutorInputAsyncResult* PressKey(const FWidgetExecutorPressKeyRequest& Request);

	/**
	 * Push a gamepad axis (eg: "Gamepad_LeftX") to a value for DurationSeconds, then back to 0, for analog navigation
	 * or an analog cursor. Completes once the axis is back at rest. DurationSeconds 0 leaves the axis at the value.
	 * It goes to whatever has focus, or to the widget Ref names, which is focused first, the first value following on
	 * the next frame.
	 * Eg: {"request": {"key": "Gamepad_LeftX", "value": 1.0, "durationSeconds": 0.5}}
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Execute"), Category = "WidgetExecutor")
	UE_API UWidgetExecutorInputAsyncResult* AnalogInput(const FWidgetExecutorAnalogInputRequest& Request);

	/**
	 * Debugging only: press a key and leave it held until KeyUp, to inspect the state between the two halves (eg:
	 * focus moving on press). Prefer PressKey. Do not interleave unrelated tools while it is held. A held modifier
	 * (eg: LeftShift) is carried by the key events sent after it only: the pointer tools take their own Modifiers,
	 * and a widget reading Slate's global modifier state does not see it.
	 * Eg: {"request": {"key": "LeftShift"}}
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Execute"), Category = "WidgetExecutor")
	UE_API FWidgetExecutorInputResponse KeyDown(const FWidgetExecutorKeyRequest& Request);

	/** Release a key held by KeyDown. Refused, with nothing sent, when the key is not held. Eg: {"request": {"key": "LeftShift"}} */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Execute"), Category = "WidgetExecutor")
	UE_API FWidgetExecutorInputResponse KeyUp(const FWidgetExecutorKeyRequest& Request);

	/**
	 * Debugging only: press a mouse button on a widget, or at a screen point when Ref is None, and leave it held until
	 * MouseUp, to inspect pressed visuals, capture or drag detection. Prefer Click and Drag. While held, the widget
	 * keeps mouse capture (in PIE the game viewport receives no pointer input), so send MouseUp in the same sequence.
	 * Eg: {"request": {"ref": "q_12"}} or {"request": {"screenPosition": {"x": 640, "y": 360}}}
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Execute"), Category = "WidgetExecutor")
	UE_API FWidgetExecutorPointerResponse MouseDown(const FWidgetExecutorMouseDownRequest& Request);

	/**
	 * Move the pointer and the OS cursor to a point in a widget, or a screen point when Ref is None. A button held by
	 * MouseDown stays held, so MouseDown, MouseMove and MouseUp drag step by step. The point is not hit-tested.
	 * Eg: {"request": {"ref": "q_12"}} or {"request": {"screenPosition": {"x": 640, "y": 360}}}
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Write"), Category = "WidgetExecutor")
	UE_API FWidgetExecutorPointerResponse MouseMove(const FWidgetExecutorMouseMoveRequest& Request);

	/**
	 * Release a mouse button where the pointer is, ending a MouseDown. Refused, with nothing sent, when MouseDown does
	 * not hold the button, since a lone release clicks a hovered menu entry.
	 * Eg: {"request": {"button": "Left"}}
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Execute"), Category = "WidgetExecutor")
	UE_API FWidgetExecutorPointerResponse MouseUp(const FWidgetExecutorMouseUpRequest& Request);

	/**
	 * Debugging only: put a finger down on a widget, or a screen point when Ref is None, and leave it until TouchEnd.
	 * Prefer Click and Drag with bTouch. Several fingers can be down on different TouchIndex values (eg: a pinch).
	 * Eg: {"request": {"ref": "q_12", "touchIndex": 0}}
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Execute"), Category = "WidgetExecutor")
	UE_API FWidgetExecutorPointerResponse TouchStart(const FWidgetExecutorTouchRequest& Request);

	/** Move a finger TouchStart put down. Eg: {"request": {"screenPosition": {"x": 640, "y": 360}, "touchIndex": 0}} */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Execute"), Category = "WidgetExecutor")
	UE_API FWidgetExecutorPointerResponse TouchMove(const FWidgetExecutorTouchRequest& Request);

	/** Lift a finger TouchStart put down. Eg: {"request": {"touchIndex": 0}} */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Execute"), Category = "WidgetExecutor")
	UE_API FWidgetExecutorPointerResponse TouchEnd(const FWidgetExecutorTouchEndRequest& Request);

	/**
	 * Release everything MouseDown, TouchStart, KeyDown and AnalogInput still hold, a timed AnalogInput included.
	 * Call it whenever a split sequence is interrupted. Held input is also released when PIE ends or a game map
	 * unloads, and after WidgetExecutor.HeldInputTimeoutSeconds (default 100) without a held-input call, but those
	 * are safety nets. Takes no arguments.
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Execute"), Category = "WidgetExecutor")
	UE_API FWidgetExecutorReleaseHeldInputResponse ReleaseHeldInput();

	/**
	 * List the input that is active right now, without changing it: mouse buttons down and the widget holding the
	 * pointer, fingers down, keyboard and gamepad keys held, gamepad axes away from rest, the focused widget of each
	 * Slate user, and the calls still running. Use it before a split sequence, after an interrupted one, or when an
	 * action is refused because something is held. Takes no arguments.
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Read"), Category = "WidgetExecutor")
	UE_API FWidgetExecutorInputStateResponse GetInputState() const;

	/** Give a widget focus for a Slate user, eg: before PressKey or gamepad navigation. Eg: {"request": {"ref": "q_12"}} */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Write"), Category = "WidgetExecutor")
	UE_API FWidgetExecutorResponseBase Focus(const FWidgetExecutorFocusRequest& Request);

	/**
	 * Pick an option from a combo box, or any widget that shows a list of options when clicked: clicks it, waits
	 * over the next frames for the option with the requested text to appear, and clicks it. Works whether the list
	 * opens in its own window (editor) or inside the same one (game viewports). Completes once, with SelectedOption
	 * on success. An empty SelectedOption with Result Unhandled means the widget was clicked but no option was:
	 * ErrorMessage lists the text that appeared instead, and what the click opened is still open. Only options the
	 * list has built are found, so scroll a long list to the option first.
	 * Eg: {"request": {"ref": "q_12", "option": "High"}}
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Execute"), Category = "WidgetExecutor")
	UE_API UWidgetExecutorSelectOptionAsyncResult* SelectOption(const FWidgetExecutorSelectOptionRequest& Request);

	/**
	 * Check, without acting, whether pointer input would reach a widget at a point or across an N x N lattice, and
	 * what is in the way, eg: a covering widget, or a Hidden or Collapsed one. Use it to diagnose a refused action or
	 * to find a clickable spot on a partly covered widget. On Linux and Mac the answer depends on which window the
	 * real cursor is over, since those platforms hit-test that window first.
	 * Eg: {"request": {"ref": "q_12"}} or {"request": {"ref": "q_12", "grid": 4}}
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Read"), Category = "WidgetExecutor")
	UE_API FWidgetExecutorHitTestResponse HitTest(const FWidgetExecutorHitTestRequest& Request) const;

	/**
	 * Capture a widget or window as an image, to verify the result of an action. Ref None captures the active window.
	 * Fails in a process that does not render (-nullrhi, servers), where there are no pixels to read back.
	 * Eg: {"request": {"ref": "q_12"}} or {"request": {}}
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Read"), Category = "WidgetExecutor")
	UE_API FWidgetExecutorScreenshotResponse Screenshot(const FWidgetExecutorScreenshotRequest& Request) const;

	/**
	 * Bring the window holding a widget (or the window itself) to front and give it focus, keeping the focus of a
	 * widget already focused inside it. Eg: {"request": {"ref": "q_12"}}
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Write"), Category = "WidgetExecutor")
	UE_API FWidgetExecutorResponseBase ActivateWindow(const FWidgetExecutorRefRequest& Request);

	/**
	 * Ask the window holding a widget to close, as its close button would. On the main window this asks the editor
	 * or the game to quit. Eg: {"request": {"ref": "q_12"}}
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Execute"), Category = "WidgetExecutor")
	UE_API FWidgetExecutorResponseBase CloseWindow(const FWidgetExecutorRefRequest& Request);

	/**
	 * Resize the window holding a widget, or maximize it to the primary work area. Returns the applied rect.
	 * Eg: {"request": {"ref": "q_12", "width": 1280, "height": 720}} or {"request": {"ref": "q_12", "bMaximize": true}}
	 */
	UFUNCTION(meta = (PythonCallable, AIRuntimeCallable, AIAccessMode = "Write"), Category = "WidgetExecutor")
	UE_API FWidgetExecutorResizeWindowResponse ResizeWindow(const FWidgetExecutorResizeWindowRequest& Request);

private:
	/** Releases held input when a PIE or game world is torn down (PIE ending, or a map change under -game), since its widgets go with it. */
	void OnWorldCleanup(UWorld* World, bool bSessionEnded, bool bCleanupResources);

	/** Drops a pending Drag, Type or timed AnalogInput, which all run as steps after Slate's tick. */
	void CancelStep(int32 StepId);

	FDelegateHandle WorldCleanupHandle;

	/** Created by Initialize and destroyed by Deinitialize, so the class default object and a subsystem without Slate hold none. */
	TSharedPtr<UE::WidgetExecutor::Private::FSelectOptionRunner> SelectOptionRunner;
	TSharedPtr<UE::WidgetExecutor::Private::FPostSlateTickRunner> PostSlateTickRunner;

	/** What the split tools hold between calls. Destroying it releases everything. */
	TSharedPtr<UE::WidgetExecutor::Private::FHeldInput> HeldInput;
};

#undef UE_API
