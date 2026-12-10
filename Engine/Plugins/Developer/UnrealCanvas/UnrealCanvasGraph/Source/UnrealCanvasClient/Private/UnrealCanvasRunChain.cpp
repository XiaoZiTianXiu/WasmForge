// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasRunChain.h"

#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasBoardDocCache.h"
#include "UnrealCanvasClientModule.h"
#include "UnrealCanvasContainerRun.h"
#include "UnrealCanvasLlmRequest.h"
#include "UnrealCanvasLlmRun.h"
#include "UnrealCanvasNodeDisplay.h"
#include "UnrealCanvasRunCoordinator.h"
#include "UnrealCanvasRunStateStore.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasRunChain"

namespace
{
	/** The node's title, for a message a user has to act on. */
	FText NodeLabel(const TSharedPtr<FUnrealCanvasBoardDoc>& Doc, const FString& NodeId)
	{
		if (!Doc.IsValid())
		{
			return FText::FromString(NodeId);
		}
		return FText::FromString(
			UnrealCanvasNodeDisplay::Label(Doc->FindNodeById(NodeId), FUnrealCanvasRunContext::FromCaches().Manifest));
	}

	/** "Waiting its turn", as the node draws it: busy, indeterminate, with the reason in the chip. */
	void MarkQueued(const FUnrealCanvasRunKey& Key, const TArray<FString>& CanvasPath)
	{
		FUnrealCanvasNodeRunState Queued;
		Queued.Status = EUnrealCanvasNodeStatus::Running;
		Queued.StatusMessage = TEXT("Queued");
		FUnrealCanvasRunStateStore::Get().Set(Key, Queued, CanvasPath);
	}

	void MarkError(const FUnrealCanvasRunKey& Key, const TArray<FString>& CanvasPath, const FText& Message)
	{
		FUnrealCanvasNodeRunState Failed;
		Failed.Status = EUnrealCanvasNodeStatus::Error;
		Failed.ErrorMessage = Message.ToString();
		FUnrealCanvasRunStateStore::Get().Set(Key, Failed, CanvasPath);
	}

	/**
	 * A container while the canvas inside it runs.
	 *
	 * Indeterminate on purpose. The container has no percentage of its own -- its progress is however
	 * many of its child's nodes have finished, which is a number the child's own chips already show --
	 * and a fabricated bar on the container would be a second, disagreeing account of the same work.
	 */
	void MarkRunningContainer(const FUnrealCanvasRunKey& Key, const TArray<FString>& CanvasPath)
	{
		FUnrealCanvasNodeRunState Running;
		Running.Status = EUnrealCanvasNodeStatus::Running;
		Running.StatusMessage = TEXT("Running");
		Running.RunStartedAtMs = FUnrealCanvasNodeRunState::NowMs();
		FUnrealCanvasRunStateStore::Get().Set(Key, Running, CanvasPath);
	}
}

FUnrealCanvasRunChain& FUnrealCanvasRunChain::Get()
{
	static FUnrealCanvasRunChain Instance;
	return Instance;
}

void FUnrealCanvasRunChain::EnsureSubscribed()
{
	if (RunFinishedHandle.IsValid())
	{
		return;
	}

	// Subscribed for the life of the process rather than per chain. A subscription torn down when the
	// last chain ends would have to be re-added from inside a handler on the next Start, and adding to
	// a multicast delegate while it is broadcasting is exactly the shape that goes wrong once a year.
	RunFinishedHandle = FUnrealCanvasRunCoordinator::Get().OnRunFinished().AddRaw(this, &FUnrealCanvasRunChain::HandleRunFinished);

	// One handler, both routes. The delegates are the same shape on purpose, so "a step finished" is one
	// piece of logic here rather than one per way a step can be dispatched.
	LlmRunFinishedHandle = FUnrealCanvasLlmRun::Get().OnRunFinished().AddRaw(this, &FUnrealCanvasRunChain::HandleRunFinished);
}

bool FUnrealCanvasRunChain::Start(
	const TSharedRef<FUnrealCanvasBoardDoc>& Doc,
	const FString& CanvasId,
	const TArray<FString>& TargetNodeIds,
	const FUnrealCanvasRunContext& Context,
	const TArray<FString>& CanvasPath,
	const FUnrealCanvasExternalInputs& External,
	FText& OutError)
{
	if (Chains.Contains(CanvasId))
	{
		OutError = LOCTEXT("AlreadyRunning", "This canvas is already running. Stop it first.");
		return false;
	}

	FUnrealCanvasRunPlan Plan;
	if (!FUnrealCanvasRunPlan::Build(*Doc, CanvasId, TargetNodeIds, Context.Manifest, Context.Cache, Plan, OutError))
	{
		return false;
	}

	if (Plan.NumSteps() == 0)
	{
		// Only reachable when every target was itself unrunnable, since a target is always scheduled.
		OutError = LOCTEXT("NothingToRunAtAll", "Nothing here is a kind this editor can run.");
		return false;
	}

	EnsureSubscribed();

	FActiveChain& Chain = Chains.Add(CanvasId);
	Chain.CanvasId = CanvasId;
	Chain.CanvasPath = CanvasPath;
	Chain.Doc = Doc;
	Chain.Plan = MoveTemp(Plan);
	Chain.External = External;

	// Everything the first pump will not dispatch is marked queued *before* the pump, so there is no
	// frame in which a node the user asked for looks untouched.
	const TArray<FString> FirstReady = Chain.Plan.ReadySteps(Chain.Done, Chain.InFlight);
	for (const FUnrealCanvasRunStep& Step : Chain.Plan.Steps)
	{
		if (!FirstReady.Contains(Step.NodeId))
		{
			MarkQueued(FUnrealCanvasRunKey{ CanvasId, Step.NodeId }, CanvasPath);
		}
	}

	Pump(CanvasId);
	return true;
}

void FUnrealCanvasRunChain::Pump(const FString& CanvasId)
{
	// Re-found rather than passed. Dispatching can end the chain -- a synchronous refusal on the only
	// ready step does exactly that -- and a reference held across that is a reference into a removed
	// map entry.
	FActiveChain* Chain = Chains.Find(CanvasId);
	if (!Chain)
	{
		return;
	}

	if (Chain->FailedNodeId.IsEmpty())
	{
		const TArray<FString> Ready = Chain->Plan.ReadySteps(Chain->Done, Chain->InFlight);
		for (const FString& NodeId : Ready)
		{
			// Re-found on every iteration, and this is not caution for its own sake. Dispatching a
			// container inserts a SECOND entry into `Chains` -- the child canvas's own chain -- and a
			// TMap insertion can rehash, so a pointer held across one points into freed storage. The
			// document cache serves an already-fetched child synchronously, so that insertion lands
			// inside this loop rather than a turn of the loop later.
			Chain = Chains.Find(CanvasId);
			if (!Chain || !Chain->FailedNodeId.IsEmpty())
			{
				break;
			}

			const FUnrealCanvasRunStep* Step = Chain->Plan.FindStep(NodeId);
			const bool bIsContainer = Step != nullptr && Step->bIsContainer;
			const FString ChildCanvasId = Step != nullptr ? Step->ChildCanvasId : FString();

			Chain->InFlight.Add(NodeId);

			FText Error;
			bool bStarted = false;
			if (bIsContainer)
			{
				bStarted = StartContainerStep(CanvasId, NodeId, ChildCanvasId, Error);
			}
			else if (Step != nullptr && FUnrealCanvasLlmRequest::Handles(Step->Kind))
			{
				// A direct route -- no service schema, no server execution. Signature-identical to the
				// coordinator's Start, which is why a step of this kind needs nothing else from the chain:
				// it queues, reports and cancels through the same three calls every other step uses.
				bStarted = FUnrealCanvasLlmRun::Get().Start(
					Chain->Doc.ToSharedRef(), CanvasId, NodeId, FUnrealCanvasRunContext::FromCaches(),
					Chain->CanvasPath, Chain->External, Error);
			}
			else
			{
				// The context is re-derived per dispatch; see FUnrealCanvasRunContext::FromCaches.
				bStarted = FUnrealCanvasRunCoordinator::Get().Start(
					Chain->Doc.ToSharedRef(), CanvasId, NodeId, FUnrealCanvasRunContext::FromCaches(),
					Chain->CanvasPath, Chain->External, Error);
			}

			if (bStarted)
			{
				continue;
			}

			// A refusal is this node failing, and it is reported through the same path a failed
			// generation takes -- otherwise a chain stopped by an unroutable pin would look, to a
			// caller listening on OnChainFinished, like a chain that simply ended.
			Chain = Chains.Find(CanvasId);
			if (!Chain)
			{
				return;
			}
			Chain->InFlight.Remove(NodeId);
			Chain->FailedNodeId = NodeId;
			Chain->FailureMessage = Error;
			MarkError(FUnrealCanvasRunKey{ CanvasId, NodeId }, Chain->CanvasPath, Error);
			break;
		}
	}

	Chain = Chains.Find(CanvasId);
	if (!Chain)
	{
		return;
	}

	if (!Chain->FailedNodeId.IsEmpty())
	{
		MarkAbandoned(*Chain, Chain->FailedNodeId);
	}

	// Nothing in flight and nothing dispatched means there is nothing left that can happen: either
	// every step finished, or the chain stopped. Both end here, and which one it was is Finish's
	// question, not this one's.
	if (Chain->InFlight.Num() == 0)
	{
		Finish(CanvasId);
	}
}

bool FUnrealCanvasRunChain::StartContainerStep(
	const FString& CanvasId,
	const FString& NodeId,
	const FString& ChildCanvasId,
	FText& OutError)
{
	if (ChildCanvasId.IsEmpty())
	{
		// Only reachable if the document was edited between plan and dispatch, which is why the plan
		// carries the id it read rather than re-reading it here.
		OutError = LOCTEXT("ContainerNoChild", "This node no longer points at a canvas, so there is nothing inside it to run.");
		return false;
	}

	if (Chains.Contains(ChildCanvasId))
	{
		// One chain per canvas, and here it is doing real work: this is a container pointing back at a
		// canvas already running -- a cycle, or two containers sharing one child. Both would have two
		// chains writing results into one document, and refusing names it instead of recursing.
		OutError = LOCTEXT("ContainerChildBusy", "The canvas inside this node is already running.");
		return false;
	}

	FActiveChain* Chain = Chains.Find(CanvasId);
	if (!Chain || !Chain->Doc.IsValid())
	{
		OutError = LOCTEXT("ContainerParentGone", "The canvas holding this node was closed.");
		return false;
	}

	const FUnrealCanvasRunContext Context = FUnrealCanvasRunContext::FromCaches();

	// Resolved from the PARENT document, now, while it is in hand -- not later from inside the child's
	// chain, which has no way back up to the wires feeding the container.
	const FUnrealCanvasExternalInputs External =
		UnrealCanvasContainerRun::ResolveExternalInputs(*Chain->Doc, CanvasId, NodeId, Context.Cache);

	const TArray<FString> CanvasPath = Chain->CanvasPath;
	MarkRunningContainer(FUnrealCanvasRunKey{ CanvasId, NodeId }, CanvasPath);

	// Fires inline when the child document is already cached, which it is for any subgraph the user has
	// opened or whose tiles are on screen. Everything below must therefore be safe to run before this
	// function returns.
	FUnrealCanvasBoardDocCache::Get().Request(ChildCanvasId,
		[this, CanvasId, NodeId, ChildCanvasId, External, CanvasPath](TSharedPtr<FUnrealCanvasBoardDoc> ChildDoc)
	{
		FActiveChain* Parent = Chains.Find(CanvasId);
		if (!Parent || !Parent->InFlight.Contains(NodeId))
		{
			// Stopped while the document was in flight. Nothing to fail and nobody to tell.
			return;
		}

		if (!ChildDoc.IsValid())
		{
			FailStep(CanvasId, NodeId,
				LOCTEXT("ContainerLoadFailed", "The canvas inside this node could not be loaded."));
			return;
		}

		const FUnrealCanvasRunContext InnerContext = FUnrealCanvasRunContext::FromCaches();
		const TArray<FString> Targets = UnrealCanvasContainerRun::ResolveTargets(*ChildDoc, InnerContext.Manifest);
		if (Targets.Num() == 0)
		{
			FailStep(CanvasId, NodeId,
				LOCTEXT("ContainerNothingInside", "Nothing inside this node is something this editor can run."));
			return;
		}

		TArray<FString> ChildPath = CanvasPath;
		ChildPath.Add(ChildCanvasId);

		// Both links registered BEFORE the child starts, because a child whose every step is refused
		// finishes synchronously inside Start -- and the completion it broadcasts has to find the
		// container waiting for it, or the parent's step stays in flight forever.
		ContainerByChildCanvas.Add(ChildCanvasId, FContainerLink{ CanvasId, NodeId });
		Parent->ChildCanvasIds.Add(ChildCanvasId);
		Parent = nullptr; // Start inserts into `Chains`; the pointer above does not survive it.

		FText StartError;
		if (!Start(ChildDoc.ToSharedRef(), ChildCanvasId, Targets, InnerContext, ChildPath, External, StartError))
		{
			ContainerByChildCanvas.Remove(ChildCanvasId);
			if (FActiveChain* Live = Chains.Find(CanvasId))
			{
				Live->ChildCanvasIds.Remove(ChildCanvasId);
			}
			FailStep(CanvasId, NodeId, StartError);
		}
	});

	return true;
}

void FUnrealCanvasRunChain::FailStep(const FString& CanvasId, const FString& NodeId, const FText& Message)
{
	FActiveChain* Chain = Chains.Find(CanvasId);
	if (!Chain || !Chain->InFlight.Contains(NodeId))
	{
		return;
	}

	Chain->InFlight.Remove(NodeId);
	if (Chain->FailedNodeId.IsEmpty())
	{
		// First failure wins, for the same reason it does in HandleRunFinished.
		Chain->FailedNodeId = NodeId;
		Chain->FailureMessage = Message;
	}
	MarkError(FUnrealCanvasRunKey{ CanvasId, NodeId }, Chain->CanvasPath, Message);

	Pump(CanvasId);
}

void FUnrealCanvasRunChain::CompleteContainerStep(const FString& ChildCanvasId, bool bSuccess, const FText& Message)
{
	FContainerLink Link;
	if (!ContainerByChildCanvas.RemoveAndCopyValue(ChildCanvasId, Link))
	{
		// An ordinary chain the user started themselves. Every chain ends through here, so this is the
		// common case rather than an anomaly.
		return;
	}

	FActiveChain* Parent = Chains.Find(Link.ParentCanvasId);
	if (!Parent)
	{
		// The parent was cancelled, which is what cancelled this child. Nothing to report into.
		return;
	}
	Parent->ChildCanvasIds.Remove(ChildCanvasId);

	if (!Parent->InFlight.Contains(Link.ParentNodeId))
	{
		return;
	}

	if (!bSuccess)
	{
		FailStep(Link.ParentCanvasId, Link.ParentNodeId, Message);
		return;
	}

	const TSharedPtr<FUnrealCanvasBoardDoc> ChildDoc = FUnrealCanvasBoardDocCache::Get().Find(ChildCanvasId);
	if (!ChildDoc.IsValid() || !Parent->Doc.IsValid())
	{
		FailStep(Link.ParentCanvasId, Link.ParentNodeId,
			LOCTEXT("ContainerDocGone", "A canvas was closed before the results could be recorded."));
		return;
	}

	const FUnrealCanvasRunContext Context = FUnrealCanvasRunContext::FromCaches();
	const UnrealCanvasContainerRun::FContainerOutputs Outputs = UnrealCanvasContainerRun::CollectOutputs(
		Parent->Doc->FindNodeById(Link.ParentNodeId), *ChildDoc, ChildCanvasId, Context.Cache);

	FText WriteError;
	if (!UnrealCanvasContainerRun::WriteSnapshotVersion(
		*Parent->Doc, Link.ParentNodeId, ChildCanvasId, Outputs, WriteError))
	{
		FailStep(Link.ParentCanvasId, Link.ParentNodeId, WriteError);
		return;
	}

	UE_LOGF(LogUnrealCanvasClient, Log, "[chain] container %ls/%ls collected %d output(s) of %d from %ls",
		*Link.ParentCanvasId, *Link.ParentNodeId,
		Outputs.OutputValues.IsValid() ? Outputs.OutputValues->Values.Num() : 0,
		Outputs.NumOutputsSeen, *ChildCanvasId);

	// The step is not done until the parent document holds the snapshot. Same rule the coordinator
	// applies to a generated result, and the same reason: a downstream node dispatched against an
	// unsaved version would read the document the server still has.
	const FString ParentCanvasId = Link.ParentCanvasId;
	const FString ParentNodeId = Link.ParentNodeId;
	Parent->Doc->Save([this, ParentCanvasId, ParentNodeId](bool bSaved, const FText& Error)
	{
		if (!bSaved)
		{
			FailStep(ParentCanvasId, ParentNodeId, Error);
			return;
		}

		FActiveChain* Chain = Chains.Find(ParentCanvasId);
		if (!Chain || !Chain->InFlight.Contains(ParentNodeId))
		{
			return;
		}

		Chain->InFlight.Remove(ParentNodeId);
		Chain->Done.Add(ParentNodeId);

		// Cleared rather than set idle: the document now carries the snapshot, so the node's own
		// versions are the truth and a live state on top of them would be a second opinion.
		FUnrealCanvasRunStateStore::Get().Clear(FUnrealCanvasRunKey{ ParentCanvasId, ParentNodeId });

		Pump(ParentCanvasId);
	});
}

void FUnrealCanvasRunChain::HandleRunFinished(const FUnrealCanvasRunKey& Key, bool bSuccess, const FText& Message)
{
	FActiveChain* Chain = Chains.Find(Key.CanvasId);
	if (!Chain || !Chain->InFlight.Contains(Key.NodeId))
	{
		// Not ours: a single-node Run on the same canvas, or a run this chain already gave up on.
		return;
	}

	Chain->InFlight.Remove(Key.NodeId);

	if (bSuccess)
	{
		Chain->Done.Add(Key.NodeId);
	}
	else if (Chain->FailedNodeId.IsEmpty())
	{
		// First failure wins. A later one is a run that was already in flight when the chain stopped,
		// and naming it would blame the node that reported last rather than the node that broke.
		Chain->FailedNodeId = Key.NodeId;
		Chain->FailureMessage = Message;
	}

	Pump(Key.CanvasId);
}

void FUnrealCanvasRunChain::MarkAbandoned(FActiveChain& Chain, const FString& FailedNodeId)
{
	const TArray<FString> Blocked = Chain.Plan.BlockedBy(FailedNodeId);
	const FText FailedLabel = NodeLabel(Chain.Doc, FailedNodeId);

	for (const FUnrealCanvasRunStep& Step : Chain.Plan.Steps)
	{
		if (Step.NodeId == FailedNodeId || Chain.Done.Contains(Step.NodeId) || Chain.InFlight.Contains(Step.NodeId))
		{
			continue;
		}

		const FUnrealCanvasRunKey Key{ Chain.CanvasId, Step.NodeId };

		if (Blocked.Contains(Step.NodeId))
		{
			// Named, because "skipped" alone sends the user looking for a second failure that is not
			// there. This node is grey because of that node.
			MarkError(
				Key,
				Chain.CanvasPath,
				FText::Format(LOCTEXT("SkippedFmt", "Not run: {0} failed."), FailedLabel));
		}
		else
		{
			// Never dispatched, but nothing it needed went wrong either. Clearing it back to whatever
			// the document says is the honest answer -- an error badge here would be this editor
			// claiming a failure that did not happen.
			FUnrealCanvasRunStateStore::Get().Clear(Key);
		}
	}
}

void FUnrealCanvasRunChain::Finish(const FString& CanvasId)
{
	FActiveChain Chain;
	if (!Chains.RemoveAndCopyValue(CanvasId, Chain))
	{
		return;
	}

	const bool bSuccess = Chain.FailedNodeId.IsEmpty() && Chain.Done.Num() == Chain.Plan.NumSteps();

	FText Message;
	if (bSuccess)
	{
		Message = Chain.Done.Num() == 1
			? LOCTEXT("ChainDoneOne", "Ran 1 node.")
			: FText::Format(LOCTEXT("ChainDoneFmt", "Ran {0} nodes."), FText::AsNumber(Chain.Done.Num()));
	}
	else if (!Chain.FailedNodeId.IsEmpty())
	{
		const int32 NotRun = Chain.Plan.NumSteps() - Chain.Done.Num() - 1;
		Message = FText::Format(
			LOCTEXT("ChainFailedFmt", "{0} failed: {1}"),
			NodeLabel(Chain.Doc, Chain.FailedNodeId),
			Chain.FailureMessage);
		if (NotRun > 0)
		{
			// Appended rather than folded into one format string, so the sentence the user sees about
			// the failure is the same one a single-node run would have shown, with the consequence
			// added -- not a differently-worded message for the same failure.
			Message = FText::Format(
				LOCTEXT("ChainFailedWithSkipsFmt", "{0} {1} more did not run."), Message, FText::AsNumber(NotRun));
		}
	}
	else
	{
		Message = LOCTEXT("ChainStopped", "Stopped.");
	}

	FinishedEvent.Broadcast(CanvasId, bSuccess, Message);

	// After the broadcast, so a listener watching the child canvas sees it end before the container
	// above it changes state -- and after the map entry is gone, so a container step that fails here
	// can start a fresh chain on the same canvas on a retry.
	CompleteContainerStep(CanvasId, bSuccess, Message);
}

bool FUnrealCanvasRunChain::IsInChain(const FString& CanvasId, const FString& NodeId) const
{
	const FActiveChain* Chain = Chains.Find(CanvasId);
	if (!Chain)
	{
		return false;
	}
	return Chain->Plan.FindStep(NodeId) != nullptr && !Chain->Done.Contains(NodeId);
}

void FUnrealCanvasRunChain::Cancel(const FString& CanvasId)
{
	FActiveChain Chain;
	if (!Chains.RemoveAndCopyValue(CanvasId, Chain))
	{
		return;
	}

	// Downwards first. A chain running inside a container of this one is this chain's own work, and
	// leaving it would keep a subgraph generating -- and billing -- under a node the user just stopped.
	// This entry is already out of the map, so each child's completion finds no container to report
	// into and unwinds quietly.
	for (const FString& ChildCanvasId : Chain.ChildCanvasIds)
	{
		Cancel(ChildCanvasId);
	}

	// Removed from the map first, on purpose: FUnrealCanvasRunCoordinator::Cancel finishes the run
	// synchronously and broadcasts, and a handler that still found this chain would treat the cancel
	// as a failure and start naming nodes that were "not run" because the user pressed Stop.
	for (const FString& NodeId : Chain.InFlight)
	{
		// Both routes, unconditionally: a key belongs to at most one of them and the other's Cancel is a
		// no-op, so this needs no per-step record of which route took it.
		const FUnrealCanvasRunKey Key{ CanvasId, NodeId };
		FUnrealCanvasRunCoordinator::Get().Cancel(Key);
		FUnrealCanvasLlmRun::Get().Cancel(Key);
	}

	// Everything not finished, including what was in flight. The coordinator's Cancel has already
	// cleared the runs it knew about and a second Clear is a no-op (the released path is removed with
	// it) -- but a CONTAINER step was never the coordinator's, so nothing else would ever take its
	// spinner down.
	for (const FUnrealCanvasRunStep& Step : Chain.Plan.Steps)
	{
		if (!Chain.Done.Contains(Step.NodeId))
		{
			FUnrealCanvasRunStateStore::Get().Clear(FUnrealCanvasRunKey{ CanvasId, Step.NodeId });
		}
	}

	FinishedEvent.Broadcast(CanvasId, false, LOCTEXT("ChainCancelled", "Stopped."));

	CompleteContainerStep(CanvasId, false, LOCTEXT("ChainCancelled", "Stopped."));
}

void FUnrealCanvasRunChain::CancelAll()
{
	TArray<FString> CanvasIds;
	Chains.GetKeys(CanvasIds);
	for (const FString& CanvasId : CanvasIds)
	{
		Cancel(CanvasId);
	}
}

#undef LOCTEXT_NAMESPACE
