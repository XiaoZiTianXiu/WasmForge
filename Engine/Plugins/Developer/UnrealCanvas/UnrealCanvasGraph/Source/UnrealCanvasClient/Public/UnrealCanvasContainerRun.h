// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasRunRequest.h"

class FJsonObject;
class FUnrealCanvasBoardDoc;
class FUnrealCanvasNodeKindManifest;
class FUnrealCanvasResultCache;

/**
 * Running a node whose contents are another canvas.
 *
 * A subgraph or workflow node is not dispatched to a service -- there is no schema for it and no
 * provider to call. Running it means running the canvas inside it and then recording, on the
 * container, what came out. That is four document questions, and they are here rather than in
 * FUnrealCanvasRunChain for the same reason FUnrealCanvasRunPlan is not in there: they are pure functions of
 * (document, manifest, cache), so they can be checked against the real canvas corpus with no
 * server, no editor and no generation. The chain keeps only the part that has to be asynchronous.
 *
 * **Nothing here asks what kind a node is.** A container is a node carrying a child-canvas pointer
 * (`UnrealCanvasChildCanvas::ResolveLiveId`), which is a document fact; `subgraph` and `workflow` are the
 * two kinds that carry one today and a third would work with no change here.
 *
 * ── The clone question, and why this does not clone ──────────────────────────────────────────
 *
 * The web clones the child canvas on every run after the first: `cloneCanvasForVersion` deep-copies
 * the document under a fresh id, and the SOURCE becomes the historical snapshot while the clone
 * carries on as the live child. That is what gives a container a browsable version history.
 *
 * This runs in place and carries exactly ONE snapshot version, refreshed rather than appended. The
 * reason is not effort, it is correctness under the shape that is actually available: without a
 * clone, `_snapshotCanvasId` is always the live child id, so appending one version per run would
 * mint duplicate version ids on one node -- and the web's own snapshot cleanup DELETES the canvas a
 * removed version names, which with duplicates would delete the live child out from under the
 * container. That is not a hypothetical: the reference corpus already holds one such node, two
 * snapshots 26 seconds apart both carrying the same id, and UnrealCanvas.ContainerRun.RealCorpus reports
 * it by name. Refresh-in-place is precedented rather than invented: the web's
 * `workflowVersionsAsNodes` mode already specifies exactly "each run overwrites its single result in
 * place".
 *
 * The consequence is a stated regression -- container version history is not browsable in Slate --
 * and it is a regression in this editor only: the document stays legible to the web UI, which reads
 * the one snapshot as the container's current result.
 *
 * It also removes a need rather than deferring one. `WorkflowAdapter` writes `_exposedResults` into
 * the snapshot because after a clone the live child no longer holds the run's results, so a face
 * would have nothing to read. Running in place leaves those results exactly where the face looks
 * for them, in both UIs, so that block is not written here -- see CollectOutputs.
 */
namespace UnrealCanvasContainerRun
{
	/** True when running this node means running another canvas. The whole test is whether it points
	 *  at one; see UnrealCanvasChildCanvas. */
	UNREALCANVASCLIENT_API bool IsContainer(const TSharedPtr<FJsonObject>& NodeJson);

	/**
	 * Has a previous run already recorded outputs on this container?
	 *
	 * This is a container's answer to FUnrealCanvasRunPlan's rule 2, and it needs its own function because
	 * the ordinary one gets it backwards. A snapshot version names a canvas and carries an EMPTY
	 * `files` array -- in all 252 snapshots of the reference corpus -- so a file-shaped test reports
	 * "no content" on every subgraph that has ever run, and a chain would re-run the whole tree
	 * beneath the node the user pressed Run on.
	 *
	 * True when any snapshot version carries a non-empty `metadata._outputValues`. Non-empty rather
	 * than merely present, because a container whose child produced nothing writes the block anyway
	 * and reusing that would feed the next node an input it does not have.
	 */
	UNREALCANVASCLIENT_API bool HasRecordedOutputs(const TSharedPtr<FJsonObject>& NodeJson);

	/**
	 * What the parent wired into this container, ready to hand to the child's run.
	 *
	 * One entry per connected input pin of the container, keyed by that pin's id -- which is the id
	 * the child's `canvasInput` node hands out on its output pin, and therefore the id an edge inside
	 * the child arrives with. A pin whose upstream has nothing of its family to give is left out
	 * rather than mapped to an empty string, so a downstream refusal names the real problem ("the
	 * node wired to X has no image result yet") instead of an empty path.
	 */
	UNREALCANVASCLIENT_API FUnrealCanvasExternalInputs ResolveExternalInputs(
		const FUnrealCanvasBoardDoc& ParentDoc,
		const FString& ParentCanvasId,
		const FString& ParentNodeId,
		const FUnrealCanvasResultCache& Cache);

	/**
	 * Which nodes inside the child a run of the container should target.
	 *
	 * One rule, and it is deliberately kind-free: **a runnable node with no runnable consumer
	 * downstream of it** -- the child's sinks. That subsumes the two cases the web spells out
	 * separately (the node feeding a `canvasOutput`, and a workflow's exposed sinks), because a
	 * `canvasOutput` is not runnable and so does not consume anything, and it needs no list of
	 * terminal kinds to maintain. Everything upstream of a sink is then handled by FUnrealCanvasRunPlan's
	 * existing rule 2: reused when it already has content, scheduled when it does not.
	 *
	 * A nested container counts as runnable, which is what makes containers nest: the sink of a
	 * subgraph may be another subgraph, and it gets targeted, planned and recursed into like anything
	 * else.
	 *
	 * Empty when the child has nothing this editor can run. The caller reports that; it is not an
	 * error worth inventing here, because "an empty subgraph" and "a subgraph of nothing but inputs"
	 * are the same answer to the same question.
	 */
	UNREALCANVASCLIENT_API TArray<FString> ResolveTargets(
		const FUnrealCanvasBoardDoc& ChildDoc,
		const FUnrealCanvasNodeKindManifest& Manifest);

	/** What the child produced, in the shape a snapshot version records it. */
	struct FContainerOutputs
	{
		/**
		 * `metadata._outputValues` for the snapshot: one entry per resolved child output, keyed by the
		 * PARENT's output pin name.
		 *
		 * Pin name, not pin id, and that is not a detail: `_outputValues` is read by pin name
		 * everywhere -- FUnrealCanvasRunRequest's own upstream resolution reads it that way, and so does the
		 * web. Keying by id here would produce a container whose downstream wires resolve to nothing.
		 */
		TSharedPtr<FJsonObject> OutputValues;

		/** How many child outputs were walked, including ones that resolved to nothing. Reported so a
		 *  container that ran fine but produced nothing reads differently from one with no outputs at
		 *  all. */
		int32 NumOutputsSeen = 0;
	};

	/**
	 * Read the child's `canvasOutput` nodes and turn them into the container's outputs.
	 *
	 * Mirrors `collectSubgraphOutputValues`: outputs in x-then-y position order (that ordering is the
	 * document's only statement of which output is "first", and the primary-output rule depends on
	 * it), each output pin's incoming edge followed to its source node's ACTIVE result, and the key
	 * taken from the parent pin matched by id first and by name second, falling back to the child
	 * pin's own name. Corpus: 145 child output pins match their parent by id, 1 by name, 2 have no
	 * parent output pin at all and take the fallback.
	 */
	UNREALCANVASCLIENT_API FContainerOutputs CollectOutputs(
		const TSharedPtr<FJsonObject>& ParentNodeJson,
		const FUnrealCanvasBoardDoc& ChildDoc,
		const FString& ChildCanvasId,
		const FUnrealCanvasResultCache& Cache);

	/**
	 * Record a container run on the parent node, and mark the document dirty.
	 *
	 * The version is `type: "snapshot"` with `id` and `canvasId` both the child canvas id, an empty
	 * `files` array and the outputs under `metadata._outputValues` -- the shape measured across all
	 * 252 snapshot versions in the reference corpus, where `id === canvasId` and `files` is empty in
	 * every one of them.
	 *
	 * REFRESHED, not appended: an existing snapshot naming this same child canvas is replaced in
	 * place. See the note at the top of this file for why appending would be wrong rather than merely
	 * verbose.
	 *
	 * Clears the status fields a previous run may have stranded, exactly as
	 * FUnrealCanvasRunCoordinator::AppendResultVersion does -- a node whose document still says `error`
	 * stays red under a result it just produced.
	 */
	UNREALCANVASCLIENT_API bool WriteSnapshotVersion(
		FUnrealCanvasBoardDoc& ParentDoc,
		const FString& ParentNodeId,
		const FString& ChildCanvasId,
		const FContainerOutputs& Outputs,
		FText& OutError);
}
