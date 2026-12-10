// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasRunPlan.h"
#include "UnrealCanvasRunRequest.h"

class FUnrealCanvasBoardDoc;
struct FUnrealCanvasRunContext;
struct FUnrealCanvasRunKey;

/**
 * Runs a plan: dispatches each node when its inputs are ready, and stops when one of them fails.
 *
 * This is the layer FUnrealCanvasRunCoordinator deliberately does not have -- its header says so, and
 * that boundary is kept rather than widened. The coordinator still knows how to run exactly one
 * node; this subscribes to its OnRunFinished and decides which node is next. The consequence worth
 * stating is that a chain is not a transaction: every node it completes has already persisted its
 * own version and is keepable, so a chain that fails at step three leaves two real results behind
 * rather than rolling anything back. That is what the web does too, and it is what makes a retry
 * cheap -- the second attempt reuses the two that worked.
 *
 * **Readiness, not a cursor.** The dispatcher holds two sets -- done and in-flight -- and asks the
 * plan what is ready after every completion. There is no position to advance and nothing to keep in
 * sync, so two branches finishing in an order nobody predicted needs no special case; it is the
 * ordinary path.
 *
 * **Queued nodes are shown as busy.** A step waiting on its upstream writes `running` with "Queued"
 * to FUnrealCanvasRunStateStore. Leaving it idle would be the more literal answer and the worse one: the
 * user pressed Run on a node and the honest reading of a grey node is "nothing happened".
 *
 * One chain per canvas. A second Start on a canvas that already has one running is refused rather
 * than merged, because merging means deciding what a target already in flight for a different set
 * of reasons should now mean, and refusing gives the user a Stop button and an obvious next move.
 *
 * ── Containers: a chain whose step is another chain ─────────────────────────────────────────────
 *
 * A subgraph or workflow step has nothing to dispatch -- there is no service for it. It runs the
 * canvas inside it instead, as a **second chain keyed by the child canvas id**, and the parent's step
 * completes when that chain finishes. So the recursion needs no recursive function: it falls out of
 * one map keyed by canvas, and a subgraph three deep is three entries in it.
 *
 * Three consequences worth stating, because each is a decision:
 *
 *  - **One chain per canvas still holds, and it is what stops a cycle.** A container whose child
 *    canvas contains a container pointing back at an ancestor tries to Start a chain on a canvas that
 *    already has one, and is refused with a message rather than recursing until the stack runs out.
 *    Two containers on one canvas pointing at the *same* child hit the same refusal, which is honest
 *    -- they would be writing over each other's results in a shared document.
 *  - **Progress needs no new plumbing.** The child chain runs with `CanvasPath + childCanvasId`, and
 *    FUnrealCanvasRunStateStore already increments every canvas on that path, so a container chip at any
 *    depth answers "is anything happening in there" from one map lookup with no child document
 *    loaded.
 *  - **The child canvas is run in place, not cloned.** See UnrealCanvasContainerRun's header for why, and
 *    for the version-history regression that follows from it.
 *
 * Game thread only, like everything it calls.
 */
class UNREALCANVASCLIENT_API FUnrealCanvasRunChain
{
public:
	/** Process-wide, like the coordinator it drives. */
	static FUnrealCanvasRunChain& Get();

	/**
	 * Plan these targets and start dispatching.
	 *
	 * Returns false with a reason fit to show a user, having changed nothing, when the plan cannot be
	 * built (unknown node, cycle) or a chain is already running on this canvas. A plan that builds but
	 * whose first dispatch is refused is NOT a false return -- the chain started, and the refusal is
	 * reported on the node and through OnChainFinished, which is where a multi-node failure has to be
	 * reported anyway.
	 */
	bool Start(
		const TSharedRef<FUnrealCanvasBoardDoc>& Doc,
		const FString& CanvasId,
		const TArray<FString>& TargetNodeIds,
		const FUnrealCanvasRunContext& Context,
		const TArray<FString>& CanvasPath,
		FText& OutError)
	{
		return Start(Doc, CanvasId, TargetNodeIds, Context, CanvasPath, FUnrealCanvasExternalInputs::None(), OutError);
	}

	/**
	 * As above, with values supplied from outside the canvas.
	 *
	 * `External` is what a parent container wired into this canvas, keyed by the id of the container's
	 * input pin -- which is the same id the child's `canvasInput` node hands out, so an edge inside the
	 * child finds it without a name match. Held for the life of the chain and handed to every dispatch,
	 * because a canvas input is not consumed by the first node that reads it: three nodes can be wired
	 * to the same input pin and all three need the value.
	 */
	bool Start(
		const TSharedRef<FUnrealCanvasBoardDoc>& Doc,
		const FString& CanvasId,
		const TArray<FString>& TargetNodeIds,
		const FUnrealCanvasRunContext& Context,
		const TArray<FString>& CanvasPath,
		const FUnrealCanvasExternalInputs& External,
		FText& OutError);

	/** Is a chain dispatching on this canvas right now? */
	bool IsActive(const FString& CanvasId) const { return Chains.Contains(CanvasId); }

	/** Is this node part of a chain -- running now, or waiting its turn? What a Stop button on a
	 *  queued node needs to know, since the coordinator has never heard of it yet. */
	bool IsInChain(const FString& CanvasId, const FString& NodeId) const;

	/** Stop the chain on this canvas: cancel whatever is in flight, drop everything queued. */
	void Cancel(const FString& CanvasId);

	/** Stop every chain. What closing a project does. */
	void CancelAll();

	/** Fired once per chain when it stops, for any reason. `bSuccess` is true only when every step
	 *  produced a version. */
	DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnChainFinished, const FString& /*CanvasId*/, bool /*bSuccess*/, const FText& /*Message*/);
	FOnChainFinished& OnChainFinished() { return FinishedEvent; }

private:
	FUnrealCanvasRunChain() = default;

	struct FActiveChain
	{
		FString CanvasId;
		TArray<FString> CanvasPath;
		TSharedPtr<FUnrealCanvasBoardDoc> Doc;
		FUnrealCanvasRunPlan Plan;

		/** The context is three references into process-wide caches (see FUnrealCanvasRunContext), so the
		 *  chain re-makes one per dispatch from the same caches rather than storing a struct of
		 *  references whose lifetime it cannot vouch for across a four-minute generation. */
		TSet<FString> Done;
		TSet<FString> InFlight;

		/** What a parent container wired in, if this chain is a container's child. Empty otherwise. */
		FUnrealCanvasExternalInputs External;

		/** Child canvases this chain has chains running on right now, so a Stop reaches all the way
		 *  down rather than leaving a subgraph generating under a cancelled parent. */
		TSet<FString> ChildCanvasIds;

		/** Set on the first failure. Kept so the final message can name the node that broke the chain
		 *  rather than the last one to report. */
		FString FailedNodeId;
		FText FailureMessage;
	};

	/** The container step a child chain reports back to. */
	struct FContainerLink
	{
		FString ParentCanvasId;
		FString ParentNodeId;
	};

	/** Dispatch everything the plan says is ready, and end the chain if nothing is left in flight.
	 *  Takes an id rather than the chain, because dispatching can end it. */
	void Pump(const FString& CanvasId);

	/**
	 * Begin a container step: fetch the child canvas, work out its targets, and start a chain on it.
	 *
	 * Returns false only for what can be decided here and now. Everything after the fetch is
	 * asynchronous and reports through FailStep, because the document may not be in hand -- and it
	 * fires INLINE when the document already is, so a caller must be safe to be failed before this
	 * returns.
	 */
	bool StartContainerStep(
		const FString& CanvasId,
		const FString& NodeId,
		const FString& ChildCanvasId,
		FText& OutError);

	/** Report a step as failed from outside Pump's dispatch loop, and pump again. */
	void FailStep(const FString& CanvasId, const FString& NodeId, const FText& Message);

	/** A child chain ended; complete (or fail) the container step waiting on it. Collects the child's
	 *  outputs and writes the container's snapshot version before the step counts as done. */
	void CompleteContainerStep(const FString& ChildCanvasId, bool bSuccess, const FText& Message);

	void HandleRunFinished(const FUnrealCanvasRunKey& Key, bool bSuccess, const FText& Message);

	/** Mark queued-but-never-started steps so the user is not left reading a grey node. */
	void MarkAbandoned(FActiveChain& Chain, const FString& FailedNodeId);

	void Finish(const FString& CanvasId);

	void EnsureSubscribed();

	TMap<FString, FActiveChain> Chains;

	/**
	 * Which container step is waiting on which child canvas's chain.
	 *
	 * Keyed by the CHILD canvas id because that is what a finishing chain knows about itself -- it has
	 * no idea it was started by anyone. Keeping the link here rather than on the child chain also means
	 * a cancelled parent leaves nothing for the child to write into: the entry goes with the parent.
	 */
	TMap<FString, FContainerLink> ContainerByChildCanvas;

	FDelegateHandle RunFinishedHandle;

	/** The same handler on the direct route's delegate. Two handles rather than one because they are two
	 *  delegates; the handler behind them is one, which is the part that matters. */
	FDelegateHandle LlmRunFinishedHandle;

	FOnChainFinished FinishedEvent;
};
