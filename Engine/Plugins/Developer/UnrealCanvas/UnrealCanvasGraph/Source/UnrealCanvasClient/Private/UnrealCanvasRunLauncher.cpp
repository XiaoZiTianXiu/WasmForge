// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasRunLauncher.h"

#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasContainerRun.h"
#include "UnrealCanvasJsonRead.h"
#include "UnrealCanvasLlmRequest.h"
#include "UnrealCanvasLlmRun.h"
#include "UnrealCanvasManifestCache.h"
#include "UnrealCanvasNodeKindManifest.h"
#include "UnrealCanvasResultCache.h"
#include "UnrealCanvasRunChain.h"
#include "UnrealCanvasRunCoordinator.h"
#include "UnrealCanvasRunStateStore.h"
#include "UnrealCanvasServiceRegistryCache.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasRunLauncher"

namespace
{
	/**
	 * Both caches, in order, then the body.
	 *
	 * Chained rather than fired in parallel because there is nothing to gain from overlapping them --
	 * the second EnsureLoaded is free when the registry is already here, which after the first run of
	 * a session it always is -- and a chain has one failure path where two in flight have three.
	 */
	void WithCaches(TFunction<void(bool bReady, const FText& Error)> Body)
	{
		FUnrealCanvasManifestCache::Get().EnsureLoaded(
			[Body = MoveTemp(Body)](bool bManifestOk, const FText& ManifestError) mutable
			{
				if (!bManifestOk)
				{
					Body(false, ManifestError);
					return;
				}
				FUnrealCanvasServiceRegistryCache::Get().EnsureLoaded(MoveTemp(Body));
			});
	}

	/** The `kind` of a node on this document, or None when there is no such node. */
	FName KindOf(const FUnrealCanvasBoardDoc& Doc, const FString& NodeId)
	{
		const TSharedPtr<FJsonObject> NodeJson = Doc.FindNodeById(NodeId);
		const FString Kind = UnrealCanvasJson::ReadString(NodeJson, TEXT("kind"));
		return Kind.IsEmpty() ? FName() : FName(*Kind);
	}
}

bool FUnrealCanvasRunLauncher::IsRunnableKind(FName Kind)
{
	// Before the manifest, and not gated on it: a direct route needs nothing from the server to know it
	// can run this, so an `llm` node's Run button is live on the first canvas of a session rather than
	// appearing a round trip later.
	if (FUnrealCanvasLlmRequest::Handles(Kind))
	{
		return true;
	}

	const FUnrealCanvasManifestCache& Cache = FUnrealCanvasManifestCache::Get();
	if (!Cache.IsLoaded())
	{
		return false;
	}

	const FUnrealCanvasNodeKind* KindDef = Cache.GetManifest().FindKind(Kind);
	return KindDef != nullptr && !KindDef->ServiceCategory.IsNone();
}

bool FUnrealCanvasRunLauncher::IsRunnableNode(const TSharedPtr<FJsonObject>& NodeJson, FName Kind)
{
	// The document first, and deliberately without the manifest: a container is runnable whether or
	// not the caches have landed, because the fact that makes it runnable is in the node itself. That
	// also means a container's Run button does not flicker into existence on the first canvas of a
	// session the way a generator's does.
	if (UnrealCanvasContainerRun::IsContainer(NodeJson))
	{
		return true;
	}

	return IsRunnableKind(Kind);
}

TArray<FString> FUnrealCanvasRunLauncher::ResolveCanvasPath(const FString& CanvasId)
{
	const TArray<FString>& Visible = FUnrealCanvasRunStateStore::Get().GetVisibleCanvasPath();
	if (Visible.Num() > 0 && Visible.Last() == CanvasId)
	{
		return Visible;
	}

	return CanvasId.IsEmpty() ? TArray<FString>() : TArray<FString>{ CanvasId };
}

void FUnrealCanvasRunLauncher::Run(
	const TSharedRef<FUnrealCanvasBoardDoc>& Doc,
	const FString& CanvasId,
	const FString& NodeId,
	const TArray<FString>& CanvasPath,
	TFunction<void(bool, const FText&)> OnResult)
{
	WithCaches(
		[Doc, CanvasId, NodeId, CanvasPath, OnResult = MoveTemp(OnResult)](bool bReady, const FText& CacheError)
		{
			FText Error;
			bool bStarted = false;

			if (!bReady)
			{
				// Named as what it is. A registry that would not load is a server problem, and reporting
				// it as "this node cannot run" would send the user looking at the node.
				Error = FText::Format(
					LOCTEXT("CachesFmt", "The server could not be asked what this node needs: {0}"),
					CacheError);
			}
			else
			{
				const FUnrealCanvasRunContext Context = FUnrealCanvasRunContext::FromCaches();

				// Which route runs this node. The two Starts are signature-identical, so choosing is one
				// question asked of the route rather than a branch that reshapes the call.
				bStarted = FUnrealCanvasLlmRequest::Handles(KindOf(*Doc, NodeId))
					? FUnrealCanvasLlmRun::Get().Start(
						Doc, CanvasId, NodeId, Context, CanvasPath, FUnrealCanvasExternalInputs::None(), Error)
					: FUnrealCanvasRunCoordinator::Get().Start(
						Doc, CanvasId, NodeId, Context, CanvasPath, FUnrealCanvasExternalInputs::None(), Error);
			}

			const FUnrealCanvasRunKey Key{ CanvasId, NodeId };

			// Not over a live run. `Start` refuses a second dispatch with "this node is already
			// running", and writing that as an error state would replace a working node's throbber and
			// progress bar with a red banner -- the one refusal whose whole point is that the run is
			// fine. Asked of both routes, because either may be the one holding it.
			if (!bStarted && !FUnrealCanvasRunCoordinator::Get().IsRunning(Key) && !FUnrealCanvasLlmRun::Get().IsRunning(Key))
			{
				FUnrealCanvasNodeRunState Refused;
				Refused.Status = EUnrealCanvasNodeStatus::Error;
				Refused.ErrorMessage = Error.ToString();
				FUnrealCanvasRunStateStore::Get().Set(Key, Refused, CanvasPath);
			}

			if (OnResult)
			{
				OnResult(bStarted, Error);
			}
		});
}

void FUnrealCanvasRunLauncher::RunChain(
	const TSharedRef<FUnrealCanvasBoardDoc>& Doc,
	const FString& CanvasId,
	const TArray<FString>& NodeIds,
	const TArray<FString>& CanvasPath,
	TFunction<void(bool, const FText&)> OnResult)
{
	WithCaches(
		[Doc, CanvasId, NodeIds, CanvasPath, OnResult = MoveTemp(OnResult)](bool bReady, const FText& CacheError)
		{
			FText Error;
			bool bStarted = false;

			if (!bReady)
			{
				Error = FText::Format(
					LOCTEXT("ChainCachesFmt", "The server could not be asked what these nodes need: {0}"),
					CacheError);
			}
			else
			{
				bStarted = FUnrealCanvasRunChain::Get().Start(
					Doc, CanvasId, NodeIds, FUnrealCanvasRunContext::FromCaches(), CanvasPath, Error);
			}

			// A refusal to plan lands on the node the user pressed, for the same reason a refusal to
			// dispatch does -- and on the FIRST target only, because a cycle or an unknown id is one
			// fact about the gesture, not one fact per node, and painting it on five nodes would read
			// as five separate failures.
			if (!bStarted && NodeIds.Num() > 0)
			{
				const FUnrealCanvasRunKey Key{ CanvasId, NodeIds[0] };
				if (!FUnrealCanvasRunCoordinator::Get().IsRunning(Key))
				{
					FUnrealCanvasNodeRunState Refused;
					Refused.Status = EUnrealCanvasNodeStatus::Error;
					Refused.ErrorMessage = Error.ToString();
					FUnrealCanvasRunStateStore::Get().Set(Key, Refused, CanvasPath);
				}
			}

			if (OnResult)
			{
				OnResult(bStarted, Error);
			}
		});
}

bool FUnrealCanvasRunLauncher::IsRunning(const FString& CanvasId, const FString& NodeId)
{
	// A queued step counts. It has no execution yet -- the coordinator has never heard of it -- but it
	// is drawn busy and Cancel below can genuinely stop it, which is the test this answers: not "is
	// there an HTTP request in flight" but "is there something here for a Stop button to do".
	//
	// Both routes are asked rather than the node's kind consulted first, because a key belongs to at
	// most one of them and neither needs a document to answer -- which is what lets this stay callable
	// from a widget that has an id and nothing else.
	const FUnrealCanvasRunKey Key{ CanvasId, NodeId };
	return FUnrealCanvasRunCoordinator::Get().IsRunning(Key)
		|| FUnrealCanvasLlmRun::Get().IsRunning(Key)
		|| FUnrealCanvasRunChain::Get().IsInChain(CanvasId, NodeId);
}

void FUnrealCanvasRunLauncher::Cancel(const FString& CanvasId, const FString& NodeId)
{
	// Stopping a node that is part of a chain stops the chain. The alternative -- cancel this one and
	// let the rest carry on -- would leave every downstream step to fail one by one on an input that
	// is never coming, and report each of those as its own error.
	if (FUnrealCanvasRunChain::Get().IsInChain(CanvasId, NodeId))
	{
		FUnrealCanvasRunChain::Get().Cancel(CanvasId);
		return;
	}

	// Both, unconditionally. A cancel on a key a route is not holding is a no-op, so asking both costs
	// nothing and needs no document -- and a Stop button that had to know which route it was stopping
	// would be one more place to get the answer wrong.
	const FUnrealCanvasRunKey Key{ CanvasId, NodeId };
	FUnrealCanvasRunCoordinator::Get().Cancel(Key);
	FUnrealCanvasLlmRun::Get().Cancel(Key);
}

void FUnrealCanvasRunLauncher::Adopt(
	const TSharedRef<FUnrealCanvasBoardDoc>& Doc,
	const FString& CanvasId,
	const TArray<FString>& CanvasPath,
	TFunction<void(int32)> OnDone)
{
	WithCaches(
		[Doc, CanvasId, CanvasPath, OnDone = MoveTemp(OnDone)](bool bReady, const FText&) mutable
		{
			if (!bReady)
			{
				// Silent, unlike Run's failure. Nobody asked for this: it fires on every canvas open, and
				// a server that is down already says so everywhere else on screen.
				if (OnDone)
				{
					OnDone(0);
				}
				return;
			}

			FUnrealCanvasRunCoordinator::Get().Adopt(Doc, CanvasId, FUnrealCanvasRunContext::FromCaches(), CanvasPath, MoveTemp(OnDone));
		});
}

#undef LOCTEXT_NAMESPACE
