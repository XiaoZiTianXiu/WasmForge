// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class FUnrealCanvasBoardDoc;

/**
 * "Run this node" for callers that should not have to know what a run needs.
 *
 * FUnrealCanvasRunCoordinator::Start takes an FUnrealCanvasRunContext -- manifest, service registry, result
 * cache -- and every one of those is a process-wide cache that may not have been fetched yet. That
 * is three lines of assembly and one ordering rule at every call site, and there are already two
 * (the node's own button and the graph's keyboard command) with the details panel's Generate button
 * to come. So the assembly lives here once, and a call site says only which node.
 *
 * Two things this adds beyond forwarding:
 *
 *  1. **It waits for the caches instead of refusing.** Both EnsureLoaded calls run their callback
 *     synchronously when the thing is already loaded, so a warm editor pays nothing -- but a Run
 *     pressed on the first canvas of a session, before the registry has landed, starts the fetch and
 *     then runs, rather than answering "still loading, try again" to a user who has no way to know
 *     when that stops being true.
 *
 *  2. **A refusal lands on the node.** A run that never starts is this node's state until something
 *     changes it, which is what the web records too (`node.status = "error"`), and a reason shown
 *     next to the node the user pressed is worth more than the same reason in a status strip at the
 *     top of the panel. The one state it will not overwrite is a live run: "already running" must not
 *     turn a working node red.
 *
 * Game thread only, like everything it calls.
 */
class UNREALCANVASCLIENT_API FUnrealCanvasRunLauncher
{
public:
	/**
	 * Whether a Run affordance belongs on this kind at all.
	 *
	 * Asked of the manifest, never of the id: a kind with a `serviceCategory` is dispatched through
	 * `/api/services/<route>`, and one without it is not something this coordinator can run -- which today
	 * is every input, constant and text kind, and also `llm`, whose direct route is out of this slice.
	 * A kind the manifest grows tomorrow gets a Run button with no change here.
	 *
	 * False while the manifest is still loading. That is the honest answer -- "this kind is runnable"
	 * is not knowable yet -- and it self-corrects, because the affordance asks per paint.
	 *
	 * Prefer `IsRunnableNode` where the node's JSON is in hand: a container is runnable for a reason
	 * the manifest cannot see.
	 */
	static bool IsRunnableKind(FName Kind);

	/**
	 * Whether a Run affordance belongs on this node.
	 *
	 * The same question as above with the document included, and that is what a container needs: a
	 * subgraph or workflow kind has no `serviceCategory` -- there is no service to call -- so the
	 * manifest alone says "not runnable" about the node whose whole content is a canvas full of
	 * runnable things. What makes it runnable is a child-canvas pointer, which is a fact about this
	 * node rather than about its kind, and two nodes of the same kind can differ on it (a subgraph
	 * whose pointer was never written is genuinely not runnable).
	 *
	 * Kind-free, like everything else about containers: see UnrealCanvasContainerRun.
	 */
	static bool IsRunnableNode(const TSharedPtr<FJsonObject>& NodeJson, FName Kind);

	/**
	 * The root-first path to this canvas, for a caller that knows a canvas id and nothing else.
	 *
	 * Every Run gesture needs one -- it is what lets FUnrealCanvasRunStateStore light the container chips
	 * above a node running three levels down -- and a widget deep inside a node body has no view of the
	 * breadcrumb stack. Answered from the store's visible path when that path ends at this canvas, and
	 * otherwise as this canvas standing alone, which is the honest answer for a node on a canvas that
	 * is not the one on screen.
	 *
	 * Never empty for a non-empty CanvasId: empty means "the canvas on screen", and a caller that had
	 * to ask is not in a position to claim that.
	 */
	static TArray<FString> ResolveCanvasPath(const FString& CanvasId);

	/**
	 * Dispatch one node, fetching whatever the dispatch needs first.
	 *
	 * `CanvasPath` is root-first and ends at CanvasId; empty means the canvas is the one on screen.
	 * OnResult reports whether it started and, when it did not, a reason already shown on the node.
	 * It runs synchronously in the common case -- do not assume a caller's Construct has finished.
	 */
	static void Run(
		const TSharedRef<FUnrealCanvasBoardDoc>& Doc,
		const FString& CanvasId,
		const FString& NodeId,
		const TArray<FString>& CanvasPath,
		TFunction<void(bool bStarted, const FText& Error)> OnResult = nullptr);

	/**
	 * Dispatch these nodes and everything upstream of them that has nothing to offer yet.
	 *
	 * This is what a Run gesture should call. `Run` above dispatches exactly one node, which is right
	 * only when the graph is already primed: FUnrealCanvasRunRequest::Build refuses when a media pin's
	 * upstream cannot be resolved, so a generator wired to a generator that has never produced
	 * anything simply would not start, and the user's only recourse was to work the dependency order
	 * out from the wires and press Run on each node by hand.
	 *
	 * Identical to `Run` for the single-node case -- a plan whose one step has no unmet dependency
	 * dispatches exactly the same request -- so this is a strictly wider gesture, not a different one.
	 *
	 * See FUnrealCanvasRunChain for what "ready" means and what happens when a step fails.
	 */
	static void RunChain(
		const TSharedRef<FUnrealCanvasBoardDoc>& Doc,
		const FString& CanvasId,
		const TArray<FString>& NodeIds,
		const TArray<FString>& CanvasPath,
		TFunction<void(bool bStarted, const FText& Error)> OnResult = nullptr);

	/**
	 * Is this editor dispatching a run for this node right now?
	 *
	 * Narrower than `UUnrealCanvasBoardGraphNode::IsEffectivelyRunning`, and the difference decides what a
	 * button does: that one counts runs inside a subgraph so the container above them shows a
	 * throbber, but there is no execution to cancel for the container itself. A Stop button drawn from
	 * the wider test would be a button that does nothing on exactly the nodes it appears on most.
	 */
	static bool IsRunning(const FString& CanvasId, const FString& NodeId);

	/** Stop a run this editor is tracking. A no-op for a node that is not running, so a Stop button
	 *  that is one frame stale costs nothing. */
	static void Cancel(const FString& CanvasId, const FString& NodeId);

	/** Re-adopt whatever the server is still running for this canvas -- the reopen path. Same cache
	 *  chain as Run, and silent: recovery that nobody asked for should not interrupt anybody. */
	static void Adopt(
		const TSharedRef<FUnrealCanvasBoardDoc>& Doc,
		const FString& CanvasId,
		const TArray<FString>& CanvasPath,
		TFunction<void(int32 NumAdopted)> OnDone = nullptr);
};
