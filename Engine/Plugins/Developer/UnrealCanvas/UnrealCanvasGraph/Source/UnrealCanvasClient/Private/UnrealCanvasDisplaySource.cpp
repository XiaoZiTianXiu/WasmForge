// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasDisplaySource.h"

#include "Dom/JsonObject.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasBoardDocCache.h"

namespace
{
	/** The lookup every caller was writing by hand. A lambda per call rather than one shared object
	 *  because FCanvasLookup is a TFunctionRef and must not outlive the call it is passed to. */
	TSharedPtr<FJsonObject> LookupCached(const FString& CanvasId)
	{
		const TSharedPtr<FUnrealCanvasBoardDoc> Doc = FUnrealCanvasBoardDocCache::Get().Find(CanvasId);
		return Doc.IsValid() && Doc->IsLoaded() ? Doc->GetRoot() : nullptr;
	}

	UnrealCanvasDisplaySource::FTarget FromResult(
		const UnrealCanvasContainerDisplay::FResult& Display,
		const TSharedPtr<FJsonObject>& NodeJson,
		const FString& OwningCanvasId,
		const FString& NodeId)
	{
		UnrealCanvasDisplaySource::FTarget Target;

		// Carried whatever the outcome. The pending id is what the walk stopped on and the fallback is
		// a historical canvas that may beat what it found -- reporting both is what turns nesting into
		// one document per rebuild instead of a dead end.
		Target.PendingCanvasId = Display.PendingCanvasId;
		Target.FallbackCanvasId = Display.FallbackCanvasId;

		if (Display.IsResolved())
		{
			Target.NodeJson = Display.SourceNode;
			Target.CanvasId = Display.SourceCanvasId;
			Target.NodeId = Display.SourceNodeId;
			Target.bViaContainer = true;
			return Target;
		}

		// Not a container, or a container whose child canvas is not in hand: the node speaks for
		// itself. A caller that draws this gets the node's own (empty) snapshot, which is correct --
		// there is nothing better to say until the pending document arrives.
		Target.NodeJson = NodeJson;
		Target.CanvasId = OwningCanvasId;
		Target.NodeId = NodeId;
		return Target;
	}
}

namespace UnrealCanvasDisplaySource
{
	TSharedPtr<FJsonObject> CachedCanvasRoot(const FString& CanvasId)
	{
		return LookupCached(CanvasId);
	}

	UnrealCanvasContainerDisplay::FResult Resolve(const TSharedPtr<FJsonObject>& NodeJson)
	{
		return UnrealCanvasContainerDisplay::Resolve(NodeJson, UnrealCanvasContainerDisplay::FCanvasLookup(LookupCached));
	}

	UnrealCanvasContainerDisplay::FResult ResolveCanvas(const FString& CanvasId)
	{
		return UnrealCanvasContainerDisplay::ResolveCanvasDeliverable(
			CanvasId, UnrealCanvasContainerDisplay::FCanvasLookup(LookupCached));
	}

	FTarget ResolveTarget(
		const TSharedPtr<FJsonObject>& NodeJson,
		const FString& OwningCanvasId,
		const FString& NodeId)
	{
		return FromResult(Resolve(NodeJson), NodeJson, OwningCanvasId, NodeId);
	}

	FTarget ResolveCanvasTarget(const FString& CanvasId)
	{
		// No node to fall back to: a canvas that delivers nothing delivers nothing, and a target with
		// a null NodeJson is how the caller hears that.
		return FromResult(ResolveCanvas(CanvasId), nullptr, FString(), FString());
	}
}

FUnrealCanvasViewStateStore& FUnrealCanvasViewStateStore::Get()
{
	static FUnrealCanvasViewStateStore Store;
	return Store;
}

FString FUnrealCanvasViewStateStore::GetActivePass(
	const FUnrealCanvasViewKey& Key,
	const TSharedPtr<FJsonObject>& NodeJson) const
{
	if (const FString* Session = ActivePasses.Find(Key))
	{
		return *Session;
	}

	if (NodeJson.IsValid())
	{
		const TSharedPtr<FJsonObject>* Params = nullptr;
		FString Pass;
		if (NodeJson->TryGetObjectField(TEXT("params"), Params) && Params
			&& (*Params)->TryGetStringField(TEXT("activeOutputPass"), Pass))
		{
			return Pass;
		}
	}

	return FString();
}

void FUnrealCanvasViewStateStore::SetActivePass(const FUnrealCanvasViewKey& Key, const FString& PassId)
{
	const FString* Existing = ActivePasses.Find(Key);
	if (Existing && *Existing == PassId)
	{
		return;
	}

	if (PassId.IsEmpty())
	{
		if (!Existing)
		{
			return;
		}
		ActivePasses.Remove(Key);
	}
	else
	{
		ActivePasses.Add(Key, PassId);
	}

	// After the write, never before: a listener's first act is to read the store back, and a surface
	// that redrew the OLD pass and never heard again is worse than one that redrew nothing.
	ActivePassChanged.Broadcast(Key);
}
