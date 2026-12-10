// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Delegates/Delegate.h"
#include "Misc/Attribute.h"

class FJsonObject;
class FUnrealCanvasBoardDoc;
class SWidget;

/**
 * What a node action is being asked to act on, and what the surface asking is able to do.
 *
 * The second half is the part worth explaining. Maximize is meaningful on a node in the graph and
 * meaningless inside the maximized view. Rather than each surface filtering the registry by name --
 * which is the per-surface conditional this codebase keeps deleting -- a surface *binds* the
 * operations it can perform and leaves the rest unbound, and the action that needs an unbound
 * operation is simply not eligible. A surface that grows a capability gets the button by binding a
 * delegate; no edit here.
 */
struct FUnrealCanvasNodeActionContext
{
	/** The document holding the node. Actions that mutate go through it, never through a file path. */
	TSharedPtr<FUnrealCanvasBoardDoc> Doc;

	/** The canvas that HOLDS the node, and the node's id on it. Not the display target -- an action
	 *  that wants the inner result of a container resolves that for itself, because Run wants this
	 *  node and Download wants the one whose picture is on screen. */
	FString CanvasId;
	FString NodeId;
	TSharedPtr<FJsonObject> NodeJson;

	/** The breadcrumb the run coordinator needs to reach `CanvasId` from the root. */
	TArray<FString> CanvasPath;

	/** Host operations. Unbound means "this surface cannot do that", not "not yet implemented". */
	FSimpleDelegate Maximize;

	bool IsValid() const { return Doc.IsValid() && NodeJson.IsValid() && !NodeId.IsEmpty(); }
};

/** Colour of the button, which is a statement about the action rather than about the surface. */
enum class EUnrealCanvasNodeActionTone : uint8
{
	Neutral,
	/** Starts work -- the one the user is looking for on a fresh node. */
	Positive,
	/** Stops or destroys something. */
	Destructive,
};

/**
 * One entry of the universal node toolbar.
 *
 * Deliberately the same shape as the web's `NODE_TOOLBAR_ACTIONS` (`src/lib/nodes/
 * nodeToolbarActions.tsx`), including the split between "eligible" (draw the button at all) and
 * "enabled" (draw it dimmed): a Download that vanishes while a node runs makes the strip's buttons
 * move under the pointer, and a Download that stays and greys says why it is not available.
 *
 * Every predicate is capability-shaped -- does this node have a result, does the conversion cache
 * know this extension, has the surface bound Maximize. None of them may ask what kind the node is.
 */
struct FUnrealCanvasNodeAction
{
	FName Id;

	/** Short glyph-ish label. Text rather than icons for now: the strip has to be legible in a
	 *  screenshot and locatable by tag, and neither needs artwork to be true. */
	FText Label;

	TFunction<FText(const FUnrealCanvasNodeActionContext&)> ToolTip;
	TFunction<bool(const FUnrealCanvasNodeActionContext&)> IsEligible;

	/** Optional. Unset means "always enabled when eligible". */
	TFunction<bool(const FUnrealCanvasNodeActionContext&)> IsEnabled;

	TFunction<void(const FUnrealCanvasNodeActionContext&)> Execute;

	EUnrealCanvasNodeActionTone Tone = EUnrealCanvasNodeActionTone::Neutral;

	/**
	 * Worth a permanent place, on any surface narrow enough to have to choose.
	 *
	 * A statement about the action, not about the surface -- Run is the thing a user is looking for on
	 * a node they just made, and Save is not. A host with room (the maximized header) shows everything
	 * and never consults this; a host without it (a node title bar competing with the node's name)
	 * draws the primaries always and the rest while the node is hovered or selected, which is what the
	 * web's floating pill does. The alternative was a per-surface list of ids, which is the conditional
	 * this registry exists to delete.
	 */
	bool bPrimary = false;
};

namespace UnrealCanvasNodeActions
{
	/** The registry, in the order the strip draws them. */
	const TArray<FUnrealCanvasNodeAction>& All();

	/** Those the given context can offer right now. */
	TArray<const FUnrealCanvasNodeAction*> EligibleFor(const FUnrealCanvasNodeActionContext& Context);

	/**
	 * A strip of buttons, one per registered action, each gating itself every frame.
	 *
	 * Takes a *provider* rather than a context because eligibility changes constantly -- a run
	 * starts, a result lands, a version is stepped -- and a strip rebuilt on each of those would
	 * churn the widget tree of every node on the canvas. The buttons exist for the lifetime of the
	 * host and collapse themselves; `SurfaceTag` prefixes their metadata tags so a driver can name
	 * "the Download on the node" apart from "the Download in the maximized view".
	 *
	 * `ShowSecondary` is the host saying whether it has room right now -- see `bPrimary`. Unset means
	 * yes, which is the right default for anything that is not fighting for width.
	 */
	TSharedRef<SWidget> BuildStrip(
		TFunction<FUnrealCanvasNodeActionContext()> Provider,
		const FString& SurfaceTag,
		TAttribute<bool> ShowSecondary = true);
}
