// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FUnrealCanvasBoardDoc;
class FUnrealCanvasNodeKindManifest;
class FUnrealCanvasResultCache;

/** One node the plan intends to run, and what has to finish before it can start. */
struct FUnrealCanvasRunStep
{
	FString NodeId;

	/** The node's kind, carried so a caller can report the plan without going back to the document. */
	FName Kind;

	/** Node ids of other steps **in this plan**. An upstream that was reused is not in here: it has
	 *  nothing left to finish, so making the step wait for it would deadlock the chain. */
	TArray<FString> DependsOn;

	/** True for a node the caller named. The distinction matters when the chain fails: "the node you
	 *  asked for failed" and "something it needed failed" are different sentences. */
	bool bIsTarget = false;

	/**
	 * True when running this step means running another canvas rather than calling a service.
	 *
	 * Carried on the step rather than re-derived at dispatch because it is a fact about the document
	 * the plan already read, and a dispatcher that asked again would be asking a *later* document --
	 * the child pointer can be re-pointed by an edit between plan and dispatch, and the two answers
	 * disagreeing is exactly the case where one half of the chain calls a service and the other half
	 * waits for a canvas.
	 */
	bool bIsContainer = false;

	/** The canvas this step runs, for a container. Empty otherwise. Same reason as above: read once,
	 *  from the document the plan was built against. */
	FString ChildCanvasId;
};

/** A node the plan walked through without scheduling, and why. */
struct FUnrealCanvasRunPlanNote
{
	FString NodeId;
	FName Kind;
	FText Reason;
};

/**
 * What running a node actually entails, worked out before anything is dispatched.
 *
 * FUnrealCanvasRunCoordinator runs the node it is handed and says so in its own header: "there is no
 * scheduler here, no topological order". That is a correct boundary and this does not move it --
 * the coordinator still runs one node. What was missing is the layer above: a generator wired to an
 * upstream generator that has never produced anything cannot run at all, because
 * FUnrealCanvasRunRequest::Build refuses when a media pin has no resolvable value. The web's executor
 * hides that by scheduling the whole upstream; in Slate the user had to press Run on each node in
 * dependency order, by hand, having worked the order out by looking at the wires.
 *
 * The split is deliberate and is the same one FUnrealCanvasRunRequest already draws: **this is a pure
 * function of the document**, so the interesting decisions -- what gets reused, what order things
 * go in, what is a cycle -- are testable with no server and no editor, and the part that can only be
 * tested against a server (FUnrealCanvasRunChain) stays as thin as that allows.
 *
 * Three rules decide the shape of a plan, and each is a judgement worth stating:
 *
 *  1. **A target always runs.** Pressing Run on a node that already has an image means "make me
 *     another one". Cache-hit parity is deliberately out of scope, and guessing at it here would
 *     make Run silently do nothing.
 *
 *  2. **An upstream is reused when it already has content.** `FUnrealCanvasNodeResult::Resolve(...)
 *     .HasContent()` is the same test the node body uses to decide whether to draw a tile, which is
 *     the point: if the user can see a result on it, the chain treats that result as the input. The
 *     alternative -- re-running everything upstream on every Run -- would turn one image generation
 *     into a four-minute cascade the user did not ask for.
 *
 *  3. **An upstream with no content is scheduled if its kind is runnable, and only noted if it is
 *     not.** An empty image *input* is not something a scheduler can fix, and refusing the whole
 *     plan for it would be this class deciding a question FUnrealCanvasRunRequest::Build already owns and
 *     answers with a better message. So the plan carries the note, dispatches anyway, and Build
 *     refuses the one node that cannot be built -- rather than two implementations of the same
 *     refusal drifting apart.
 *
 * **"Runnable" includes containers**, and that is what makes hierarchical canvases work here rather
 * than one level up. A subgraph or workflow node has no `serviceCategory` -- there is no service to
 * send it to -- so the manifest test alone reports it unrunnable, which is why a chain through a
 * subgraph used to stop at it and report "has no result and is not a kind this editor can run". A
 * container carries a child canvas instead (`UnrealCanvasContainerRun::IsContainer`, a document fact, not a
 * kind list), and a plan containing one is a plan with a nested plan inside it. Everything else here
 * is unchanged: a container is reused when it already holds outputs, waits for its own upstreams, and
 * blocks its downstreams when it fails, exactly like any other step.
 */
struct UNREALCANVASCLIENT_API FUnrealCanvasRunPlan
{
	/**
	 * Dependencies first. Ready to walk in order, though nothing has to: ReadySteps is what a
	 * dispatcher uses, and it is order-independent by construction.
	 */
	TArray<FUnrealCanvasRunStep> Steps;

	/** Upstream nodes left alone because they already have a result. */
	TArray<FUnrealCanvasRunPlanNote> Reused;

	/** Upstream nodes with nothing to offer and no way to make any -- an empty input node, a kind
	 *  this build cannot dispatch. Informational: the plan still runs, and the step that needed them
	 *  is where the failure will be reported, with Build's own words. */
	TArray<FUnrealCanvasRunPlanNote> Unrunnable;

	/**
	 * Work out the plan for one or more targets.
	 *
	 * Targets are run whether or not they already have content; everything reachable upstream of them
	 * is reused or scheduled by the rules above. A target that is upstream of another target is
	 * scheduled once, and the downstream one waits for it -- which is what makes "select the graph,
	 * press Run" mean the same thing as pressing Run on the last node.
	 *
	 * Returns false, having built nothing, for: an unloaded document, a target the document does not
	 * contain, and a cycle. A cycle is refused rather than broken because there is no correct order
	 * to pick and running the wrong one silently would produce a result generated from a stale input.
	 */
	static bool Build(
		const FUnrealCanvasBoardDoc& Doc,
		const FString& CanvasId,
		const TArray<FString>& TargetNodeIds,
		const FUnrealCanvasNodeKindManifest& Manifest,
		const FUnrealCanvasResultCache& Cache,
		FUnrealCanvasRunPlan& OutPlan,
		FText& OutError);

	/**
	 * Steps whose dependencies have all finished and which are neither finished nor already going.
	 *
	 * This is the whole scheduler. Readiness dispatch is a filter over the plan rather than a cursor
	 * into it, so a dispatcher has no position to keep in sync with reality -- ask again after every
	 * completion and the answer is right by construction, including when two branches finish in an
	 * order nobody predicted.
	 */
	TArray<FString> ReadySteps(const TSet<FString>& Done, const TSet<FString>& InFlight) const;

	/** Steps that can never run now, because something they depend on failed. Used to say what was
	 *  abandoned rather than leaving a half-run chain to be inferred from which nodes stayed grey. */
	TArray<FString> BlockedBy(const FString& FailedNodeId) const;

	/** The step for a node, or null. */
	const FUnrealCanvasRunStep* FindStep(const FString& NodeId) const;

	int32 NumSteps() const { return Steps.Num(); }

	/** A one-line account fit for a log or a toast: "3 to run, 2 reused". */
	FText Describe() const;
};
