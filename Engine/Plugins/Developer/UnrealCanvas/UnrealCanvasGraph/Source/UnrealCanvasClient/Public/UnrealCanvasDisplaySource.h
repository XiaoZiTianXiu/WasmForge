// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasContainerDisplay.h"

class FJsonObject;

/**
 * `UnrealCanvasContainerDisplay` against the document cache, plus the view state that says WHICH output of
 * a multi-pass result is on screen.
 *
 * The walk itself takes a lookup function so it can be tested with documents parsed from strings.
 * Every real caller then writes the same six lines to bind that lookup to `FUnrealCanvasBoardDocCache` --
 * and the one caller that did not (the maximize path, which built its target straight off the
 * selected EdGraph node) is exactly why maximizing a subgraph drew nothing while the same subgraph's
 * node body drew its picture. A container's own version is a snapshot, and a snapshot names a canvas
 * rather than a file, so any surface that skips this walk is guaranteed to find nothing.
 *
 * So it lives here once, and "what does this node show" has one answer for the node body, the
 * maximized view, and whatever asks next.
 */
namespace UnrealCanvasDisplaySource
{
	/** The cached root of a canvas document, or null when it is not in hand. Never fetches -- see
	 *  UnrealCanvasContainerDisplay for why a resolver that blocked on HTTP would stall the frame. */
	UNREALCANVASCLIENT_API TSharedPtr<FJsonObject> CachedCanvasRoot(const FString& CanvasId);

	/** {@link UnrealCanvasContainerDisplay::Resolve} bound to the document cache. */
	UNREALCANVASCLIENT_API UnrealCanvasContainerDisplay::FResult Resolve(const TSharedPtr<FJsonObject>& NodeJson);

	/** {@link UnrealCanvasContainerDisplay::ResolveCanvasDeliverable} bound to the document cache. What a
	 *  SPECIFIC canvas produced -- which is the question a container's version strip asks, since each
	 *  snapshot names the canvas that run left behind. */
	UNREALCANVASCLIENT_API UnrealCanvasContainerDisplay::FResult ResolveCanvas(const FString& CanvasId);

	/**
	 * Which node's result a surface should draw for `NodeJson`, and the canvas that holds it.
	 *
	 * The container walk when there is one, the node itself otherwise -- so a caller never has to ask
	 * "is this a container", which is the kind check this editor is not allowed to make.
	 *
	 * Deliberately carries NO render pass. `FResult::SourcePinId` names the inner pin the primary
	 * output was wired to, and overlaying its pass here would look like a free upgrade -- it is not:
	 * the web sets a display pass only when the user has PICKED one of a container's outputs
	 * (`resolveContainerDisplay`'s `pickedOutput` branch), and leaves the primary resolution passless
	 * so the inner producer's own selection wins. Slate has no container output picker yet, so the
	 * picked branch cannot fire, and forcing the primary pin's pass would override the tab the user
	 * clicked on the node inside. The pass belongs to the resolved node, and is read from the store
	 * under that node's key.
	 */
	struct UNREALCANVASCLIENT_API FTarget
	{
		TSharedPtr<FJsonObject> NodeJson;
		FString CanvasId;
		FString NodeId;

		/** True when the walk went one level down. Callers that must speak for the node ITSELF --
		 *  a version strip, a Run button -- check this rather than comparing ids. */
		bool bViaContainer = false;

		/** Canvas ids the walk wanted and did not have. Request them and resolve again; both are
		 *  named because the fallback may hold a better answer than what was returned. */
		FString PendingCanvasId;
		FString FallbackCanvasId;
	};

	/** Resolve `NodeJson`, which lives on `OwningCanvasId` and has id `NodeId`. */
	UNREALCANVASCLIENT_API FTarget ResolveTarget(
		const TSharedPtr<FJsonObject>& NodeJson,
		const FString& OwningCanvasId,
		const FString& NodeId);

	/** The same for a canvas rather than a node: what a snapshot's cloned canvas delivered. Returns a
	 *  target with a null NodeJson when nothing resolved. */
	UNREALCANVASCLIENT_API FTarget ResolveCanvasTarget(const FString& CanvasId);
}

/** Which node, on which canvas. Node ids are unique only within a canvas. */
struct FUnrealCanvasViewKey
{
	FString CanvasId;
	FString NodeId;

	bool operator==(const FUnrealCanvasViewKey& Other) const
	{
		return CanvasId == Other.CanvasId && NodeId == Other.NodeId;
	}

	friend uint32 GetTypeHash(const FUnrealCanvasViewKey& Key)
	{
		return HashCombine(GetTypeHash(Key.CanvasId), GetTypeHash(Key.NodeId));
	}
};

DECLARE_MULTICAST_DELEGATE_OneParam(FUnrealCanvasActivePassChanged, const FUnrealCanvasViewKey& /*Key*/);

/**
 * Which render pass the user is LOOKING at, per node.
 *
 * The web writes this into the document (`params.activeOutputPass`) because it has a save path for
 * every param edit. This editor has none yet, and inventing one for a picker would mean
 * a click on a tab dirtying a canvas the user is only browsing, on documents that in 51 corpus cases
 * cannot be saved at all. So the choice lives here for the session and the document supplies the
 * starting value, which is the same `live ? live : document` shape FUnrealCanvasRunStateStore already uses
 * and the reason both surfaces agree: the node body and its maximized view read one store.
 *
 * The regression is exact and worth stating: a pass picked in Slate is forgotten when the editor
 * closes, and a pass picked in the web UI is honoured on open. It becomes a document write the day
 * param editing lands, with nothing here to change but the writer.
 */
class UNREALCANVASCLIENT_API FUnrealCanvasViewStateStore
{
public:
	static FUnrealCanvasViewStateStore& Get();

	/** The pass to draw for a node: the session's choice, else what the document recorded, else empty
	 *  (which means "the result's own primary file" and is the right answer for anything with one
	 *  picture). `NodeJson` may be null. */
	FString GetActivePass(const FUnrealCanvasViewKey& Key, const TSharedPtr<FJsonObject>& NodeJson) const;

	/** Record the user's choice, and tell whoever is drawing that node. Broadcasts only on an actual
	 *  change, so a click on the pass already showing is inert rather than a rebuild. */
	void SetActivePass(const FUnrealCanvasViewKey& Key, const FString& PassId);

	/**
	 * Fired for the node whose pass changed, so the OTHER surface drawing it follows.
	 *
	 * The store being shared is what makes the node body and its maximized view agree at the moment
	 * one of them is built -- it is not what makes them agree afterwards. Picking a pass in the
	 * maximized view and closing it left the node underneath drawing the old one until something
	 * unrelated rebuilt it, which reads as the picker not working. Keyed rather than a bare "something
	 * changed": a canvas can hold a hundred node bodies and only one of them is looking at this node.
	 */
	FUnrealCanvasActivePassChanged& OnActivePassChanged() { return ActivePassChanged; }

	/** Session choices only, for tests. */
	void Reset() { ActivePasses.Reset(); }

private:
	TMap<FUnrealCanvasViewKey, FString> ActivePasses;
	FUnrealCanvasActivePassChanged ActivePassChanged;
};
