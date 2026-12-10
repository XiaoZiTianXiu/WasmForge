// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasRunPlan.h"

#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasChildCanvas.h"
#include "UnrealCanvasContainerRun.h"
#include "UnrealCanvasGraphEdges.h"
#include "UnrealCanvasJsonRead.h"
#include "UnrealCanvasLlmRequest.h"
#include "UnrealCanvasNodeKindManifest.h"
#include "UnrealCanvasNodeResult.h"
#include "UnrealCanvasResultCache.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasRunPlan"

namespace
{
	/** Where a node is in the walk. The three states are what makes cycle detection exact: a node
	 *  reached twice is ordinary diamond-shaped wiring, and only a node reached again *while it is
	 *  still on the stack* is a cycle. */
	enum class EVisitState : uint8
	{
		Unseen,
		OnStack,
		Settled
	};

	/** The walk's scratch state, so the recursion carries one reference instead of eight. */
	struct FPlanWalk
	{
		const FUnrealCanvasBoardDoc& Doc;
		const FString& CanvasId;
		const FUnrealCanvasNodeKindManifest& Manifest;
		const FUnrealCanvasResultCache& Cache;
		const TSet<FString>& Targets;

		FUnrealCanvasRunPlan& Plan;

		TMap<FString, EVisitState> State;
		TSet<FString> Scheduled;

		/** Node ids currently on the stack, in order, so a cycle can be reported as the loop the user
		 *  drew rather than as "there is a cycle somewhere". */
		TArray<FString> Stack;

		FText Error;
		bool bFailed = false;
	};

	bool IsRunnable(const FUnrealCanvasNodeKindManifest& Manifest, const TSharedPtr<FJsonObject>& NodeJson, FName Kind)
	{
		// A container has no `serviceCategory` because there is no service to send it to -- running it
		// means running the canvas inside it. Asked of the document rather than of a kind list, so a
		// third kind that grows a child canvas is scheduled with no change here. This test comes first
		// because it is the cheaper one and because a kind could conceivably carry both.
		if (UnrealCanvasContainerRun::IsContainer(NodeJson))
		{
			return true;
		}

		// A direct route: runnable with no `serviceCategory`, because it is not dispatched through
		// the server at all. Asked of the route rather than tested against a kind name here, so this
		// file never learns which kind that is -- see FUnrealCanvasLlmRequest::Handles.
		if (FUnrealCanvasLlmRequest::Handles(Kind))
		{
			return true;
		}

		// The manifest's own test, matching FUnrealCanvasRunLauncher::IsRunnableKind: a kind with a
		// `serviceCategory` is dispatched through `/api/services/*` and one without it is not
		// something this coordinator can run. Asked of the manifest, never of the id, so a kind the
		// server grows tomorrow is scheduled with no change here.
		const FUnrealCanvasNodeKind* KindDef = Manifest.FindKind(Kind);
		return KindDef != nullptr && !KindDef->ServiceCategory.IsNone();
	}

	/**
	 * Does this node already offer a value the next node could consume?
	 *
	 * NOT `FUnrealCanvasNodeResult::HasContent()`, and the difference is the whole of rule 2. That test asks
	 * "is there anything to DRAW", and for a node with no result it falls back to the node's own params
	 * -- `prompt`, `text`, `value`. Which is exactly right for a prompt node, whose param IS its output,
	 * and exactly wrong for a generator, whose prompt is its INPUT. Asked the drawing question, every
	 * image generator on a canvas reports content before it has ever run, so every upstream is "reused",
	 * the plan holds nothing but the node the user clicked, and the chain refuses on the missing input
	 * it was built to go and fetch. That is what this looked like live, and no unit test caught it
	 * because the fixture upstream had no prompt.
	 *
	 * So the split is on the capability rather than the kind: a kind this editor can RUN produces its
	 * output by running, so only a version counts. A kind it cannot run has no run coming, and what it
	 * holds now is all it will ever have.
	 */
	bool OffersValue(
		const TSharedPtr<FJsonObject>& NodeJson,
		const FString& CanvasId,
		const FUnrealCanvasResultCache& Cache,
		bool bRunnable)
	{
		// A container is the one runnable node whose output is not a file ON it: its snapshot names a
		// canvas and carries `_outputValues`, and `files` is empty in all 252 corpus snapshots. Asked
		// the question below, every subgraph that has ever run reports no content -- so every chain
		// through one would re-run it, turning a Run on the last node into a re-run of the entire tree.
		if (UnrealCanvasContainerRun::IsContainer(NodeJson))
		{
			return UnrealCanvasContainerRun::HasRecordedOutputs(NodeJson);
		}

		const FUnrealCanvasNodeResult Result = FUnrealCanvasNodeResult::Resolve(NodeJson, CanvasId, Cache);

		if (!bRunnable)
		{
			return Result.HasContent();
		}

		if (!Result.bHasVersion)
		{
			return false;
		}

		// Text counts only when it came from the version -- that is how an LLM upstream that has already
		// answered is reused instead of re-asked, which costs money and returns a different answer.
		if (!Result.Text.IsEmpty() && !Result.bTextFromParams)
		{
			return true;
		}

		// A version naming a blob that has been DELETED is not content either, and nothing upstream of
		// here answers that: `Resolve` tests existence only to decide whether to go looking in the cache,
		// and if the cache cannot rescue the path it leaves the dead one in place for the body to draw an
		// empty tile from. Drawing an empty tile is a fine response to a missing file; feeding that path
		// to a generator is not -- the run fails at the provider and reads as a server fault. So the
		// stat happens here, on a handful of upstreams at plan time, and the node is re-run instead.
		return !Result.PrimaryFile.IsEmpty() && FPaths::FileExists(Result.PrimaryFile);
	}

	/** Visits one node and returns whether it became a step. Sets `bFailed` on a cycle. */
	bool VisitNode(FPlanWalk& Walk, const FString& NodeId)
	{
		if (Walk.bFailed)
		{
			return false;
		}

		if (const EVisitState* Seen = Walk.State.Find(NodeId))
		{
			if (*Seen == EVisitState::OnStack)
			{
				// Report the loop, not the fact of one. The stack from the first sighting of this node
				// to here IS the cycle, and naming it is the difference between a message the user can
				// act on and one that sends them reading every wire on the canvas.
				const int32 LoopStart = Walk.Stack.Find(NodeId);
				TArray<FString> Loop(Walk.Stack.GetData() + LoopStart, Walk.Stack.Num() - LoopStart);
				Loop.Add(NodeId);

				Walk.bFailed = true;
				Walk.Error = FText::Format(
					LOCTEXT("CycleFmt", "These nodes feed each other in a loop, so there is no order to run them in: {0}"),
					FText::FromString(FString::Join(Loop, TEXT(" -> "))));
				return false;
			}

			return Walk.Scheduled.Contains(NodeId);
		}

		Walk.State.Add(NodeId, EVisitState::OnStack);
		Walk.Stack.Add(NodeId);

		ON_SCOPE_EXIT
		{
			Walk.Stack.Pop();
			Walk.State.Add(NodeId, EVisitState::Settled);
		};

		const TSharedPtr<FJsonObject> NodeJson = Walk.Doc.FindNodeById(NodeId);
		if (!NodeJson.IsValid())
		{
			// A dangling edge -- an edge naming a node that is no longer in the document. Noted rather
			// than refused, because the alternative is a canvas that cannot run at all because of a
			// stale wire the user cannot see.
			Walk.Plan.Unrunnable.Add(
				FUnrealCanvasRunPlanNote{ NodeId, FName(), LOCTEXT("NoSuchNode", "A wire leads to a node that is not on this canvas.") });
			return false;
		}

		const FName Kind = FName(*UnrealCanvasJson::ReadString(NodeJson, TEXT("kind")));
		const bool bIsTarget = Walk.Targets.Contains(NodeId);
		const bool bRunnable = IsRunnable(Walk.Manifest, NodeJson, Kind);
		const FString ChildCanvasId = UnrealCanvasChildCanvas::ResolveLiveId(NodeJson);

		if (!bIsTarget)
		{
			// Rule 2: an upstream that already has something to give is used as-is. See OffersValue for
			// why that is not the same question as "does the node body have something to draw".
			if (OffersValue(NodeJson, Walk.CanvasId, Walk.Cache, bRunnable))
			{
				Walk.Plan.Reused.Add(
					FUnrealCanvasRunPlanNote{ NodeId, Kind, LOCTEXT("AlreadyHasResult", "Already has a result, so it is used as-is.") });
				return false;
			}

			if (!bRunnable)
			{
				// Rule 3. Not a refusal: FUnrealCanvasRunRequest::Build owns the question of whether the node
				// downstream can be built without this, and it answers with a better message than a
				// guess made here.
				Walk.Plan.Unrunnable.Add(
					FUnrealCanvasRunPlanNote{ NodeId, Kind, LOCTEXT("NothingToRun", "Has no result and is not a kind this editor can run.") });
				return false;
			}
		}

		TArray<FString> DependsOn;
		for (const FString& UpstreamId : UnrealCanvasGraphEdges::UpstreamNodeIds(Walk.Doc, NodeId))
		{
			if (VisitNode(Walk, UpstreamId))
			{
				DependsOn.AddUnique(UpstreamId);
			}
			if (Walk.bFailed)
			{
				return false;
			}
		}

		// Post-order: every dependency of this node has already been appended, so the array is in
		// topological order by construction rather than by a sort that could disagree with the edges.
		FUnrealCanvasRunStep Step;
		Step.NodeId = NodeId;
		Step.Kind = Kind;
		Step.DependsOn = MoveTemp(DependsOn);
		Step.bIsTarget = bIsTarget;
		Step.bIsContainer = !ChildCanvasId.IsEmpty();
		Step.ChildCanvasId = ChildCanvasId;
		Walk.Plan.Steps.Add(MoveTemp(Step));

		Walk.Scheduled.Add(NodeId);
		return true;
	}
}

bool FUnrealCanvasRunPlan::Build(
	const FUnrealCanvasBoardDoc& Doc,
	const FString& CanvasId,
	const TArray<FString>& TargetNodeIds,
	const FUnrealCanvasNodeKindManifest& Manifest,
	const FUnrealCanvasResultCache& Cache,
	FUnrealCanvasRunPlan& OutPlan,
	FText& OutError)
{
	OutPlan = FUnrealCanvasRunPlan();

	if (!Doc.IsLoaded())
	{
		OutError = LOCTEXT("NotLoaded", "This canvas is not loaded.");
		return false;
	}

	if (TargetNodeIds.Num() == 0)
	{
		OutError = LOCTEXT("NoTargets", "Nothing was selected to run.");
		return false;
	}

	// Every target is checked before any is walked, so a typo in the fourth id does not leave a
	// half-built plan behind -- and the target set has to exist up front anyway: whether a node is a
	// target decides whether it is reused, and that answer must not depend on visit order.
	TSet<FString> Targets;
	for (const FString& NodeId : TargetNodeIds)
	{
		if (!Doc.FindNodeById(NodeId).IsValid())
		{
			OutError = FText::Format(
				LOCTEXT("NoSuchTargetFmt", "This canvas has no node '{0}'."), FText::FromString(NodeId));
			return false;
		}
		Targets.Add(NodeId);
	}

	FPlanWalk Walk{ Doc, CanvasId, Manifest, Cache, Targets, OutPlan };

	// In the order the caller named them, so a plan reported back to a user reads in the order they
	// selected things rather than in set order.
	for (const FString& NodeId : TargetNodeIds)
	{
		VisitNode(Walk, NodeId);
		if (Walk.bFailed)
		{
			OutPlan = FUnrealCanvasRunPlan();
			OutError = Walk.Error;
			return false;
		}
	}

	return true;
}

TArray<FString> FUnrealCanvasRunPlan::ReadySteps(const TSet<FString>& Done, const TSet<FString>& InFlight) const
{
	TArray<FString> Ready;
	for (const FUnrealCanvasRunStep& Step : Steps)
	{
		if (Done.Contains(Step.NodeId) || InFlight.Contains(Step.NodeId))
		{
			continue;
		}

		const bool bWaiting = Step.DependsOn.ContainsByPredicate(
			[&Done](const FString& Dep) { return !Done.Contains(Dep); });
		if (!bWaiting)
		{
			Ready.Add(Step.NodeId);
		}
	}
	return Ready;
}

TArray<FString> FUnrealCanvasRunPlan::BlockedBy(const FString& FailedNodeId) const
{
	TArray<FString> Blocked;

	// One forward pass is enough because Steps is topologically ordered: a step's dependencies are
	// always earlier in the array, so by the time this reaches a step, every ancestor's verdict is
	// already in `Blocked`.
	TSet<FString> Dead;
	Dead.Add(FailedNodeId);

	for (const FUnrealCanvasRunStep& Step : Steps)
	{
		if (Step.NodeId == FailedNodeId)
		{
			continue;
		}
		const bool bDependsOnDead = Step.DependsOn.ContainsByPredicate(
			[&Dead](const FString& Dep) { return Dead.Contains(Dep); });
		if (bDependsOnDead)
		{
			Dead.Add(Step.NodeId);
			Blocked.Add(Step.NodeId);
		}
	}

	return Blocked;
}

const FUnrealCanvasRunStep* FUnrealCanvasRunPlan::FindStep(const FString& NodeId) const
{
	return Steps.FindByPredicate([&NodeId](const FUnrealCanvasRunStep& Step) { return Step.NodeId == NodeId; });
}

FText FUnrealCanvasRunPlan::Describe() const
{
	if (Reused.Num() == 0)
	{
		return FText::Format(LOCTEXT("DescribeRunOnlyFmt", "{0} to run"), FText::AsNumber(Steps.Num()));
	}
	return FText::Format(
		LOCTEXT("DescribeFmt", "{0} to run, {1} reused"),
		FText::AsNumber(Steps.Num()),
		FText::AsNumber(Reused.Num()));
}

#undef LOCTEXT_NAMESPACE
