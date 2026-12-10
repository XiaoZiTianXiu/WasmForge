// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Layout/SlateRect.h"
#include "UObject/WeakObjectPtr.h"

#define UE_API COMMONUIDEBUGGING_API

class SCommonUIDebugOverlay;
class SWidget;
class UCommonActivatableWidget;
class UGameViewportClient;
class UWidget;
class UWorld;

/** How a widget relates to CommonUI's activation and focus state. Selects the outline color and label. */
enum class ECommonUIOverlayState : uint8
{
	/** The leafmost active node: the widget CommonUI is currently routing input and focus through. */
	Leafmost,
	/** The active root itself, i.e. the boundary of the hierarchy CommonUI considers focusable. */
	ActiveRootBoundary,
	Activated,
	/** Activated, but under a root other than the active one, so its bindings are not reachable. */
	ActivatedOutsideActiveRoot,
	Deactivated,
	/** What the leafmost node asks Slate to focus. */
	DesiredFocusTarget,
	/** What Slate has actually focused; differs from DesiredFocusTarget exactly when focus has diverged. */
	SlateFocus
};

const TCHAR* LexToString(ECommonUIOverlayState State);

/** One outline the overlay draws. */
struct FCommonUIOverlayEntry
{
	/** Preferred target: its Slate widget is re-resolved every paint so outlines track rebuilt widgets. */
	TWeakObjectPtr<const UWidget> UMGWidget;
	/** Fallback for targets with no UMG widget, such as raw Slate focus. */
	TWeakPtr<SWidget> SlateWidget;
	ECommonUIOverlayState State = ECommonUIOverlayState::Deactivated;
	/** Slate layer the widget last painted at; INDEX_NONE for focus entries and unpainted widgets. */
	int32 PaintLayer = INDEX_NONE;
	/** False for activatables that opt out of focus routing, which the label and its color call out. */
	bool bSupportsActivationFocus = true;
	FString Label;
};

/** One player's classification inputs, gathered from its router before classification runs. */
struct FCommonUIClassificationWidget
{
	UCommonActivatableWidget* Widget = nullptr;
	bool bIsInActiveRoot = false;
	/** Same value the router ranks roots by, so the overlay stacks outlines the way CommonUI does. */
	int32 PaintLayer = INDEX_NONE;
};

/**
 * Everything ClassifyOverlayEntries needs, resolved from the live router by the caller.
 *
 * The router APIs are not reachable without a PIE session, so they are gathered here rather than
 * queried during classification; that keeps classification a pure function testable windowless.
 */
struct FCommonUIClassificationInput
{
	int32 LocalPlayerIndex = INDEX_NONE;
	bool bIncludeInactive = false;
	/** Drops every activatable except the leafmost; focus entries are kept since they describe it. */
	bool bLeafmostOnly = false;
	/** Appends a [P<n>] suffix to every label; only useful when split-screen makes the player ambiguous. */
	bool bLabelPlayerIndex = false;
	/** Object name of the active root widget, from GetRootNodesDebugInfo; empty when there is no active root. */
	FString ActiveRootWidgetName;
	const UCommonActivatableWidget* Leafmost = nullptr;
	const UWidget* DesiredFocusTarget = nullptr;
	TSharedPtr<SWidget> FocusedSlateWidget;
	TArray<FCommonUIClassificationWidget> Widgets;
};

/**
 * Turn one player's activation/focus state into the entries to outline.
 *
 * Pure: no world, router or Slate access, so the state-precedence rules are unit-testable without
 * a window. Entries are appended, so callers can accumulate across local players. The activatable
 * entries this call appends are ordered by ascending PaintLayer, so painting them in order stacks
 * the outlines the way the widgets themselves are stacked.
 */
void ClassifyOverlayEntries(const FCommonUIClassificationInput& Input, TArray<FCommonUIOverlayEntry>& OutEntries);

/**
 * Choose where one label goes, in the overlay's local space.
 *
 * Labels sit above their outline by preference, but a widget flush against the top of the viewport
 * has no room there, and several outlines sharing an edge would stack their labels on the same
 * pixels. So placement falls back through candidate anchors and then nudges downward past whatever
 * is already occupied, keeping every label both on screen and readable.
 *
 * Pure: the returned rect is in the same local space as TargetRect, so callers accumulate results in
 * OccupiedRects to make later labels avoid earlier ones. Guarantees a rect inside OverlayLocalSize
 * whenever the label fits at all.
 */
FSlateRect PlaceOverlayLabel(
	const FSlateRect& TargetRect,
	const FVector2f& LabelSize,
	const FVector2f& OverlayLocalSize,
	const TArray<FSlateRect>& OccupiedRects);

struct FCommonUIVisualizerConfig
{
	bool bIncludeInactive = false;
	bool bShowLabels = true;
	/** Hide every activatable outline but the leafmost one, for screens where the full tree is noise. */
	bool bLeafmostOnly = false;
	/** The colour key and per-player input mode lines in the top-left corner. */
	bool bShowLegend = true;
};

/** A standing request to overlay a PIE window, held until that window is switched off again. */
struct FCommonUIVisualizerTarget
{
	/**
	 * Which window this covers; explicitly null covers the whole session, including clients that
	 * come up later.
	 *
	 * A console command targets the world it was typed in, so the overlay appears on the instance
	 * being looked at rather than on whichever client the engine happens to call the play world.
	 * Callers with no instance of their own - the AI tools - name no world and get all of them.
	 */
	TWeakObjectPtr<UWorld> World;
	FCommonUIVisualizerConfig Config;
};

/** What the overlay paints. Rebuilt on the visualizer's ticker and read on the game thread during paint. */
struct FCommonUIOverlayData
{
	TArray<FCommonUIOverlayEntry> Entries;
	/** Legend rows, colored per state where the row describes one, so screenshots are self-describing. */
	TArray<FString> LegendLines;
	bool bShowLabels = true;
};

/** One PIE window's overlay, with the data only that window's players contribute to. */
struct FCommonUIOverlayInstance
{
	TWeakObjectPtr<UWorld> World;
	/** Captured rather than re-resolved on teardown, so removal always targets the viewport that took it. */
	TWeakObjectPtr<UGameViewportClient> GameViewport;
	/** Copied from the target that covers this window, so each window keeps the settings it was enabled with. */
	FCommonUIVisualizerConfig Config;
	/** The SPopup wrapper actually added to the viewport; kept so removal matches what was added. */
	TSharedPtr<SWidget> OverlayHost;
	TSharedPtr<SCommonUIDebugOverlay> Overlay;
	TSharedPtr<FCommonUIOverlayData> Data;
};

/**
 * Owns the in-viewport activation/focus overlay for the current PIE session.
 *
 * Multi-client PIE runs a world per client, each in its own window with its own viewport and local
 * players, and a widget can only be outlined in the window it is rendered in. So the overlay is per
 * window rather than per session: each one carries just the players its own world owns, is switched
 * on and off on its own, and keeps the settings it was switched on with.
 *
 * Targets, not overlays, are what a caller turns on: a window that has not finished coming up gets
 * its overlay from a later refresh rather than being missed.
 *
 * Classification is refreshed on a ticker while geometry is read at paint time: a stale
 * classification mislabels a state for at most one tick, whereas stale geometry would draw outlines
 * in the wrong place on animating widgets.
 */
class FCommonUITreeVisualizer
{
public:
	static UE_API FCommonUITreeVisualizer& Get();

	/**
	 * Overlay one PIE window, or every client in the session when TargetWorld is null.
	 *
	 * Leaves any other window's overlay running; re-enabling a window that already has one re-applies
	 * InConfig to it. Fails with OutError if there is no PIE session, if TargetWorld is not part of
	 * it, or if no targeted window has a game viewport to host the overlay.
	 */
	UE_API bool Enable(UWorld* TargetWorld, const FCommonUIVisualizerConfig& InConfig, FString& OutError);

	/** Switches off one window's overlay, or every one when TargetWorld is null. Safe when already off. */
	UE_API void Disable(UWorld* TargetWorld = nullptr);

	/** Whether TargetWorld's window is covered, or whether any window is when TargetWorld is null. */
	UE_API bool IsEnabled(const UWorld* TargetWorld = nullptr) const;

private:
	bool Refresh(float DeltaTime);
	void HandleEndPIE(bool bIsSimulating);

	/** Brings the overlays in line with the targets: adds what is missing, drops what is no longer wanted. */
	void SyncOverlays();

	/** Returns false when the world's window has no viewport yet, which a later sync can still catch. */
	bool AddOverlayForWorld(UWorld& World, const FCommonUIVisualizerConfig& InConfig);

	void RemoveOverlay(FCommonUIOverlayInstance& Instance);

	/** Index of the overlay hosted in a world's window, or INDEX_NONE when that window has none. */
	int32 FindOverlayIndexForWorld(const UWorld* World) const;

	/** Index of the target for a world, or of the session-wide target when World is null. */
	int32 FindTargetIndexForWorld(const UWorld* World) const;

	/** Settings a world's window should be overlaid with, or null when no target covers it. */
	const FCommonUIVisualizerConfig* FindConfigForWorld(const UWorld* World) const;

	/**
	 * Replaces a session-wide target with one target per live client.
	 *
	 * Switching one window off has to leave the others on, which a session-wide target cannot express:
	 * it would just put the overlay back on the window that was switched off.
	 */
	void PinSessionTargetToInstances();

	/** Runs the refresh ticker and the PIE hook only while something is targeted. */
	void UpdateHooks();

	TArray<FCommonUIVisualizerTarget> Targets;
	TArray<FCommonUIOverlayInstance> Overlays;
	FTSTicker::FDelegateHandle RefreshTickerHandle;
	FDelegateHandle EndPIEHandle;
};

#undef UE_API
