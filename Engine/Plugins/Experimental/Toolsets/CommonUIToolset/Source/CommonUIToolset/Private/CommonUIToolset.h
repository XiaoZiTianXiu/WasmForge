// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Logging/LogMacros.h"
#include "ToolsetRegistry/ToolsetDefinition.h"
#include "CommonUIDebuggingTypes.h"
#include "CommonUIToolset.generated.h"

COMMONUITOOLSET_API DECLARE_LOG_CATEGORY_EXTERN(LogCommonUIToolset, Log, All);

/**
 * AI debugger for CommonUI activation & focus routing in the current PIE session.
 * Snapshots the activatable tree and input-routing state per local player, diagnoses
 * why focus is (or isn't) where CommonUI intends it, logs activation/routing events
 * over time, and provides write tools to test hypotheses (activate/deactivate widgets,
 * refresh focus, lock the input type). Every tool other than the event-log tools raises
 * a script error when no PIE session is running.
 */
UCLASS(BlueprintType, Hidden)
class UCommonUIToolset : public UToolsetDefinition
{
	GENERATED_BODY()
public:
	/** Snapshot of the CommonUI activatable tree: root nodes, action-domain roots with
	 *  children and bindings, active root, leafmost active widget, and optionally the
	 *  full-depth indented tree dump text.
	 *  @param LocalPlayerIndex -1 = all local players (one snapshot each).
	 *  @param bIncludeFullDump Include the full-depth tree text (captured from the
	 *         CommonUI.DumpActivatableTree console command); false = structured one-level data only.
	 *  @return One snapshot per matching player. Raises a script error when there is no PIE
	 *          session, or when LocalPlayerIndex names a player with no CommonUI action router. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "CommonUIToolset|Snapshot")
	static TArray<FCommonUITreeSnapshot> GetActivatableTree(int32 LocalPlayerIndex = -1, bool bIncludeFullDump = true);

	/** Everything governing whether input reaches game vs UI for a player: active input
	 *  mode and config (mouse capture/lock, move/look ignore), the viewport and player
	 *  controller flags that can block input regardless of CommonUI state, current input
	 *  device type, input type locks, held keys, leafmost widget, and current Slate focus.
	 *  @param LocalPlayerIndex -1 = all local players.
	 *  @return One state per matching player. Raises a script error when there is no PIE
	 *          session, or when LocalPlayerIndex names a player with no CommonUI action router. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "CommonUIToolset|Snapshot")
	static TArray<FCommonUIInputRoutingState> GetInputRoutingState(int32 LocalPlayerIndex = -1);

	/** Where Slate focus actually is for a player and where CommonUI intends it to be: the focused
	 *  Slate widget, its UMG and owning-activatable identity, the leafmost widget's desired focus
	 *  target, and whether focus sits inside the active root and the leafmost hierarchy.
	 *  @param LocalPlayerIndex The player to report on.
	 *  @return That player's focus state. Raises a script error when there is no PIE session or the
	 *          player has no CommonUI action router. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "CommonUIToolset|Snapshot")
	static FCommonUIFocusState GetFocusState(int32 LocalPlayerIndex = 0);

	/** All UI action bindings currently active (reachable by input) for a player.
	 *  @param LocalPlayerIndex -1 = all local players.
	 *  @return The active bindings across the matching players; empty when they hold none. Raises a
	 *          script error when there is no PIE session, or when LocalPlayerIndex names a player
	 *          with no CommonUI action router. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "CommonUIToolset|Snapshot")
	static TArray<FCommonUIActionBindingInfo> GetActionBindings(int32 LocalPlayerIndex = -1);

	/** Begin logging CommonUI events (widget activation/deactivation/rebuild, input
	 *  mode/config changes, input method changes, container displayed-widget/transition
	 *  changes) into an in-memory ring buffer. Restarting clears the buffer.
	 *  @param bCaptureCallstacks Capture a C++ callstack on each Activated/Deactivated event; heavier.
	 *  @param BufferSize Ring buffer capacity (oldest events drop when full). Must be at least 1;
	 *         a smaller value raises a script error and leaves the event logger untouched. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "CommonUIToolset|EventLog")
	static void StartEventLogging(bool bCaptureCallstacks = false, int32 BufferSize = 8192);

	/** Stop logging; the buffer is retained for querying. Does nothing when not logging. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "CommonUIToolset|EventLog")
	static void StopEventLogging();

	/** The current status of the logger: on/off, event count, dropped count, time span, subscribed players.
	 *  @return Logging status. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "CommonUIToolset|EventLog")
	static FCommonUIEventLoggerStatus GetEventLoggingStatus();

	/** Logged events, filtered.
	 *  @param WidgetNameFilter Case-insensitive substring matched against widget name and class. Empty = all.
	 *  @param EventTypeFilter One of Activated/Deactivated/WidgetRebuilt/InputModeChanged/
	 *         InputConfigChanged/InputMethodChanged/DisplayedWidgetChanged/TransitioningChanged/
	 *         FocusRedirected. Empty = all; anything else raises a script error listing the accepted values.
	 *  @param LocalPlayerIndex -1 = all players.
	 *  @param MaxCount Maximum events to return; 0 or less = unlimited.
	 *  @param bIncludeCallstacks Symbolicate and include captured callstacks (slow; only for small result sets).
	 *  @return The matching events, newest first. Empty when nothing was logged or nothing matched. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "CommonUIToolset|EventLog")
	static TArray<FCommonUIEvent> GetLoggedEvents(
		const FString& WidgetNameFilter = TEXT(""),
		const FString& EventTypeFilter = TEXT(""),
		int32 LocalPlayerIndex = -1,
		int32 MaxCount = 50,
		bool bIncludeCallstacks = false);

	/** Chronological digest of logged events, oldest first. Never carries callstacks; use
	 *  GetLoggedEvents when those are wanted.
	 *  @param MaxCount Maximum entries, taken from the most recent; 0 or less = unlimited.
	 *  @param EventTypeFilter Same values as GetLoggedEvents. Empty = all; anything else raises
	 *         a script error listing the accepted values.
	 *  @param LocalPlayerIndex -1 = all players.
	 *  @return The matching entries, oldest first. Empty when nothing was logged or nothing matched. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "CommonUIToolset|EventLog")
	static TArray<FCommonUIEvent> GetEventTimeline(
		int32 MaxCount = 200,
		const FString& EventTypeFilter = TEXT(""),
		int32 LocalPlayerIndex = -1);

	/** Activate a live activatable widget, as if the game had activated it.
	 *  @param WidgetName Widget to activate: case-insensitive substring of the widget's
	 *         object name or class name. Must resolve to exactly one live inactive widget
	 *         in the PIE world; if several match, the error lists the candidates - pass a
	 *         longer/exact name to disambiguate.
	 *  @param LocalPlayerIndex Restrict matching to this player's widgets; -1 = any player. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "CommonUIToolset|Control")
	static void ActivateWidget(const FString& WidgetName, int32 LocalPlayerIndex = -1);

	/** Deactivate a live activatable widget. Same addressing rules as ActivateWidget,
	 *  but matches only currently-active widgets.
	 *  @param WidgetName Case-insensitive substring of object or class name; must be unambiguous.
	 *  @param LocalPlayerIndex Restrict matching to this player's widgets; -1 = any player. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "CommonUIToolset|Control")
	static void DeactivateWidget(const FString& WidgetName, int32 LocalPlayerIndex = -1);

	/** Ask the router to re-apply focus to the active root's desired focus target.
	 *  @param LocalPlayerIndex The player whose router should refresh focus; raises a script error
	 *         when that player has no CommonUI action router. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "CommonUIToolset|Control")
	static void RefreshActiveRootFocus(int32 LocalPlayerIndex = 0);

	/** Lock the effective input type for a player until the lock is removed.
	 *  @param InputType One of MouseAndKeyboard, Gamepad, Touch. A type the running platform does
	 *         not support is rejected and raises a script error rather than silently not applying.
	 *  @param Reason Lock key; a later remove must use the same reason. Must not be empty.
	 *  @param LocalPlayerIndex The player whose input subsystem is locked. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "CommonUIToolset|Control")
	static void SetInputTypeLock(const FString& InputType, const FString& Reason = TEXT("CommonUIToolset"), int32 LocalPlayerIndex = 0);

	/** Remove an input type lock previously added with SetInputTypeLock.
	 *  @param Reason The lock key used when the lock was added. Raises a script error when the
	 *         player holds no lock under that reason.
	 *  @param LocalPlayerIndex The player whose input subsystem holds the lock. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "CommonUIToolset|Control")
	static void RemoveInputTypeLock(const FString& Reason = TEXT("CommonUIToolset"), int32 LocalPlayerIndex = 0);

	/** Toggle an in-viewport overlay that outlines activatable widgets, color-coded by
	 *  activation/focus state: green bold with a black halo = leafmost active node, green dashed =
	 *  activated in the active-root chain, yellow dashed = activated outside the active root, dim
	 *  grey = deactivated (only with bIncludeInactive), cyan = the leafmost widget's desired focus
	 *  target, orange = the widget actually holding Slate focus, white dashed = active root boundary.
	 *  Outlines are stacked by Slate paint layer, so the widget CommonUI treats as topmost is drawn
	 *  on top. Each activatable's label ends in [ActivationFocus] or [NoActivationFocus]; labels of
	 *  widgets that opt out of activation focus are drawn in magenta.
	 *  A legend with the active input mode and type is drawn top-left. The overlay is
	 *  hit-test-invisible, so it does not perturb the input being debugged; it is PIE-only and
	 *  auto-disables on PIE end. A multi-client session gets one overlay per client window, each
	 *  showing only the players that window owns.
	 *  @param bEnabled Turn the overlay on or off. Enabling raises a script error when there is no
	 *         PIE session or the session has no game viewport; disabling never raises.
	 *  @param bIncludeInactive Also outline deactivated activatable widgets (dim grey).
	 *  @param bShowLabels Draw widget names and state labels next to each outline.
	 *  @param bLeafmostOnly Hide every activatable outline except the leafmost active node. Focus
	 *         outlines are still drawn. Overrides bIncludeInactive.
	 *  @param bShowLegend Draw the colour key and per-player input mode lines in the top-left corner. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "CommonUIToolset|Visualization")
	static void SetTreeVisualization(bool bEnabled, bool bIncludeInactive = false, bool bShowLabels = true, bool bLeafmostOnly = false, bool bShowLegend = true);

	//~ Begin UToolsetDefinition Interface
	virtual bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End UToolsetDefinition Interface
};
