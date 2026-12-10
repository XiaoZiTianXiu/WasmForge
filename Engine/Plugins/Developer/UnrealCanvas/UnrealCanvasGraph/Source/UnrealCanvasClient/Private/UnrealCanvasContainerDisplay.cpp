// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasContainerDisplay.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UnrealCanvasChildCanvas.h"
#include "UnrealCanvasJsonRead.h"
#include "UnrealCanvasNodeKindManifest.h"

namespace UnrealCanvasContainerDisplay
{
	const TCHAR* const OutputPortKind = TEXT("canvasOutput");
}

namespace
{
	using namespace UnrealCanvasContainerDisplay;

	// An array field's object entries, from UnrealCanvasJson (UnrealCanvasJsonRead.h). Was a private copy here until
	// the clipboard needed the same walk; see that header on why the second copy did not survive.
	using UnrealCanvasJson::ReadObjectArray;

	FVector2D ReadPosition(const TSharedPtr<FJsonObject>& NodeJson)
	{
		const TSharedPtr<FJsonObject>* Position = nullptr;
		if (!NodeJson->TryGetObjectField(TEXT("position"), Position) || !Position)
		{
			// Origin, not "unsorted": a node with no position sorts first, which is the same place the
			// web puts it (`undefined - undefined` is NaN there, leaving Array.sort's order untouched --
			// but a document with an unpositioned output port is damaged either way, and first is a
			// stable answer where NaN is not).
			return FVector2D::ZeroVector;
		}

		return FVector2D(
			UnrealCanvasJson::ReadNumber(*Position, TEXT("x")).Get(0.0),
			UnrealCanvasJson::ReadNumber(*Position, TEXT("y")).Get(0.0));
	}

	bool IsInputPin(const TSharedPtr<FJsonObject>& Pin)
	{
		return UnrealCanvasJson::ReadString(Pin, TEXT("direction")) == TEXT("input");
	}

	/** Length of an array field, counting every entry -- including ones ReadObjectArray would skip.
	 *  The web tests `versions?.length`, not "how many parse", and a malformed entry still means the
	 *  node has been run. */
	int32 ArrayLength(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Object.IsValid() || !Object->TryGetArrayField(Field, Values) || !Values)
		{
			return 0;
		}
		return Values->Num();
	}

	TSharedPtr<FJsonObject> ReadObject(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field)
	{
		const TSharedPtr<FJsonObject>* Value = nullptr;
		if (!Object.IsValid() || !Object->TryGetObjectField(Field, Value) || !Value)
		{
			return nullptr;
		}
		return *Value;
	}

	/**
	 * Does this kind never earn a grid cell?
	 *
	 * Ports, constants, static value sources and anything with no execution path do not run an adapter,
	 * so they produce no thumbnail -- and this is not recoverable from the node's document, which is why
	 * the manifest transports it. Order matters at the call site: `noExecution` is what keeps a nested
	 * `subcanvas` out of a parent's candidate set even though it has a child canvas full of work, so the
	 * exclusion has to run BEFORE the container recursion, exactly as the web runs it.
	 *
	 * An unrecognised kind is NOT excluded. A manifest from a newer web build can name kinds this build
	 * has never heard of, and the failure that matters is a real result going undrawn, not a spare tile.
	 */
	bool IsExcludedKind(const TSharedPtr<FJsonObject>& NodeJson, const FUnrealCanvasNodeKindManifest* Manifest)
	{
		if (!Manifest)
		{
			return false;
		}

		const FString KindName = UnrealCanvasJson::ReadString(NodeJson, TEXT("kind"));
		const FUnrealCanvasNodeKind* Kind = KindName.IsEmpty() ? nullptr : Manifest->FindKind(FName(*KindName));
		if (!Kind)
		{
			return false;
		}

		return Kind->HasTrait(UnrealCanvasKindTraits::IsCanvasPort)
			|| Kind->HasTrait(UnrealCanvasKindTraits::IsConstant)
			|| Kind->HasTrait(UnrealCanvasKindTraits::StaticValueSource)
			|| Kind->HasTrait(UnrealCanvasKindTraits::NoExecution);
	}

	/** Record whatever documents a resolve went looking for and did not find. Both ids, because both
	 *  can improve the answer: the pending one is required, the fallback one may out-rank it. */
	void NoteMissing(const FResult& Resolved, TSet<FString>* OutMissing)
	{
		if (!OutMissing)
		{
			return;
		}
		if (!Resolved.PendingCanvasId.IsEmpty())
		{
			OutMissing->Add(Resolved.PendingCanvasId);
		}
		if (!Resolved.FallbackCanvasId.IsEmpty())
		{
			OutMissing->Add(Resolved.FallbackCanvasId);
		}
	}
}

FString UnrealCanvasContainerDisplay::FindPrimaryOutputPinId(const TSharedPtr<FJsonObject>& CanvasRoot)
{
	if (!CanvasRoot.IsValid())
	{
		return FString();
	}

	TArray<TSharedPtr<FJsonObject>> Ports;
	for (const TSharedPtr<FJsonObject>& Node : ReadObjectArray(CanvasRoot, TEXT("nodes")))
	{
		if (UnrealCanvasJson::ReadString(Node, TEXT("kind")) == OutputPortKind)
		{
			Ports.Add(Node);
		}
	}

	// Leftmost, then topmost. This is what makes "the primary output" a stable answer on the majority
	// of canvases: only 141 of 194 output-port pins in the reference corpus carry the `primary` flag,
	// so for the rest the port's position on screen IS the declaration, and a canvas with two ports
	// would otherwise resolve differently depending on array order.
	// Stable, because the web's Array.prototype.sort is: two ports at the same coordinates must keep
	// document order, and TArray::Sort (introsort) would pick one arbitrarily and could pick a
	// different one on another platform.
	Ports.StableSort([](const TSharedPtr<FJsonObject>& A, const TSharedPtr<FJsonObject>& B)
	{
		const FVector2D PosA = ReadPosition(A);
		const FVector2D PosB = ReadPosition(B);
		return PosA.X != PosB.X ? PosA.X < PosB.X : PosA.Y < PosB.Y;
	});

	// Two passes over all ports rather than one pass asking both questions per port: an explicit
	// `primary` anywhere outranks a positional first-pin everywhere, which is the whole point of the
	// flag. Merged, a leftmost port with no flag would beat a marked pin on the port beside it.
	for (const TSharedPtr<FJsonObject>& Port : Ports)
	{
		for (const TSharedPtr<FJsonObject>& Pin : ReadObjectArray(Port, TEXT("pins")))
		{
			if (IsInputPin(Pin) && UnrealCanvasJson::ReadFlag(Pin, TEXT("primary")))
			{
				return UnrealCanvasJson::ReadString(Pin, TEXT("id"));
			}
		}
	}

	for (const TSharedPtr<FJsonObject>& Port : Ports)
	{
		for (const TSharedPtr<FJsonObject>& Pin : ReadObjectArray(Port, TEXT("pins")))
		{
			if (IsInputPin(Pin))
			{
				return UnrealCanvasJson::ReadString(Pin, TEXT("id"));
			}
		}
	}

	return FString();
}

bool UnrealCanvasContainerDisplay::HasProducedResult(const TSharedPtr<FJsonObject>& NodeJson)
{
	for (const TSharedPtr<FJsonObject>& Version : ReadObjectArray(NodeJson, TEXT("versions")))
	{
		if (UnrealCanvasJson::ReadString(Version, TEXT("type")) == TEXT("result"))
		{
			return true;
		}
	}
	return false;
}

UnrealCanvasContainerDisplay::FResult UnrealCanvasContainerDisplay::ResolveCanvasDeliverable(
	const FString& CanvasId,
	const FCanvasLookup& Lookup,
	int32 MaxDepth)
{
	FResult Out;

	if (CanvasId.IsEmpty())
	{
		Out.Status = EStatus::NoOutput;
		return Out;
	}

	const TSharedPtr<FJsonObject> Root = Lookup(CanvasId);
	if (!Root.IsValid())
	{
		Out.Status = EStatus::NeedsCanvas;
		Out.PendingCanvasId = CanvasId;
		return Out;
	}

	const FString PrimaryPinId = FindPrimaryOutputPinId(Root);
	if (PrimaryPinId.IsEmpty())
	{
		// A canvas with no output port declares no deliverable. Final, not pending: no amount of
		// fetching turns this into an answer, and the caller should show the container's own state
		// rather than wait for one.
		Out.Status = EStatus::NoOutput;
		return Out;
	}

	FString SourceNodeId;
	FString SourcePinId;
	for (const TSharedPtr<FJsonObject>& Edge : ReadObjectArray(Root, TEXT("edges")))
	{
		if (UnrealCanvasJson::ReadString(Edge, TEXT("targetPinId")) == PrimaryPinId)
		{
			SourceNodeId = UnrealCanvasJson::ReadString(Edge, TEXT("sourceNodeId"));
			SourcePinId = UnrealCanvasJson::ReadString(Edge, TEXT("sourcePinId"));
			break;
		}
	}

	if (SourceNodeId.IsEmpty())
	{
		// The port exists and nothing is wired into it -- an unfinished graph, which is a real and
		// common state rather than an error.
		Out.Status = EStatus::NoOutput;
		return Out;
	}

	TSharedPtr<FJsonObject> SourceNode;
	for (const TSharedPtr<FJsonObject>& Node : ReadObjectArray(Root, TEXT("nodes")))
	{
		if (UnrealCanvasJson::ReadString(Node, TEXT("id")) == SourceNodeId)
		{
			SourceNode = Node;
			break;
		}
	}

	if (!SourceNode.IsValid())
	{
		// An edge naming a node that is not in the document. Reported as "no deliverable" rather than
		// as an error because that is what it means on screen, and the document is what is wrong.
		Out.Status = EStatus::NoOutput;
		return Out;
	}

	Out.Status = EStatus::Resolved;
	Out.SourceNode = SourceNode;
	Out.SourceCanvasId = CanvasId;
	Out.SourceNodeId = SourceNodeId;
	Out.SourcePinId = SourcePinId;

	// The source is itself a container: keep walking, because what the user should see is the terminal
	// producer, not another snapshot. Depth is spent here, once per container level, matching the web.
	if (!UnrealCanvasChildCanvas::ResolveLiveId(SourceNode).IsEmpty())
	{
		const FResult Inner = Resolve(SourceNode, Lookup, MaxDepth - 1);
		switch (Inner.Status)
		{
		case EStatus::Resolved:
			return Inner;

		case EStatus::NeedsCanvas:
			// Propagated rather than swallowed, and this is the one place this walk deliberately does
			// NOT mirror the web. There, every canvas of a project is already in memory, so an
			// unresolvable nested container means unresolvable full stop and it falls back to the
			// container node itself. Here the same condition means "not fetched yet", and falling back
			// would draw the nested container's own empty snapshot and never ask for the document that
			// would fix it.
			return Inner;

		default:
			// NoOutput / NotAContainer: the nested container has nothing better to offer, so the
			// container node we already found stays the answer. Its own snapshot may well be blank --
			// that is an honest report of a graph that has not produced anything.
			break;
		}
	}

	return Out;
}

UnrealCanvasContainerDisplay::FResult UnrealCanvasContainerDisplay::Resolve(
	const TSharedPtr<FJsonObject>& ContainerNodeJson,
	const FCanvasLookup& Lookup,
	int32 MaxDepth)
{
	FResult Out;

	const FString ChildCanvasId = UnrealCanvasChildCanvas::ResolveLiveId(ContainerNodeJson);
	if (ChildCanvasId.IsEmpty())
	{
		Out.Status = EStatus::NotAContainer;
		return Out;
	}

	if (MaxDepth <= 0)
	{
		// Containers nested past the limit, or a cycle. NoOutput rather than NotAContainer: it IS a
		// container, and the caller's fallback -- draw its own result -- is the right one either way,
		// but conflating the two would make a cycle look like a plain node in any debug readout.
		Out.Status = EStatus::NoOutput;
		return Out;
	}

	FResult Live = ResolveCanvasDeliverable(ChildCanvasId, Lookup, MaxDepth);
	if (Live.Status == EStatus::NeedsCanvas)
	{
		return Live;
	}

	if (Live.IsResolved() && HasProducedResult(Live.SourceNode))
	{
		return Live;
	}

	// ── The live child has produced nothing: look back through this container's own history ──
	// A re-run re-points `params.subgraphId` at a fresh clone immediately, so between the click and
	// the first result the live child is legitimately empty while the previous run's image is still
	// the best thing to show. Walked from the END of `versions[]` rather than from
	// `activeVersionIndex`, because during a re-run the pointer has moved and the index has not --
	// using the index would skip the version the user was actually looking at.
	const TArray<TSharedPtr<FJsonObject>> Versions = ReadObjectArray(ContainerNodeJson, TEXT("versions"));
	if (Versions.Num() > 1)
	{
		for (int32 Index = Versions.Num() - 1; Index >= 0; --Index)
		{
			const TSharedPtr<FJsonObject>& Version = Versions[Index];
			if (UnrealCanvasJson::ReadString(Version, TEXT("type")) != TEXT("snapshot"))
			{
				continue;
			}

			const FString HistoricCanvasId = UnrealCanvasJson::ReadString(Version, TEXT("canvasId"));
			if (HistoricCanvasId.IsEmpty() || HistoricCanvasId == ChildCanvasId)
			{
				continue;
			}

			const FResult Previous = ResolveCanvasDeliverable(HistoricCanvasId, Lookup, MaxDepth);
			if (Previous.IsResolved() && HasProducedResult(Previous.SourceNode))
			{
				return Previous;
			}

			if (Previous.Status == EStatus::NeedsCanvas && Live.FallbackCanvasId.IsEmpty())
			{
				// Named, and the walk continues past it. Only the FIRST unfetched candidate is
				// reported: the caller fetches one document per rebuild, so offering it the whole list
				// would be offering work it cannot take, and a container with twenty versions would ask
				// for twenty canvases to answer a question the newest one almost always answers.
				Live.FallbackCanvasId = Previous.PendingCanvasId;
			}
		}
	}

	// Whatever the live child gave, even with nothing produced -- the web returns the same, and the
	// producer's own empty state is a better report than the container's blank snapshot.
	return Live;
}

bool UnrealCanvasContainerDisplay::HasOwnContent(const TSharedPtr<FJsonObject>& NodeJson)
{
	if (!NodeJson.IsValid())
	{
		return false;
	}

	// Any version at all, snapshot included -- see the header. A container holding nothing but a
	// snapshot has been run, and the grid's question is "is this worth a tile", not "did it write bytes".
	return ArrayLength(NodeJson, TEXT("versions")) > 0
		|| ReadObject(NodeJson, TEXT("liveResult")).IsValid()
		|| ArrayLength(NodeJson, TEXT("results")) > 0;
}

double UnrealCanvasContainerDisplay::NodeRecency(const TSharedPtr<FJsonObject>& NodeJson)
{
	double Newest = 0.0;

	for (const TSharedPtr<FJsonObject>& Version : ReadObjectArray(NodeJson, TEXT("versions")))
	{
		// A version with no timestamp contributes 0 rather than disqualifying the node, matching JS
		// (`undefined > max` is false). It sorts last, which is the only honest place for it.
		Newest = FMath::Max(Newest, UnrealCanvasJson::ReadNumber(Version, TEXT("timestamp")).Get(0.0));
	}

	if (const TSharedPtr<FJsonObject> Live = ReadObject(NodeJson, TEXT("liveResult")))
	{
		Newest = FMath::Max(Newest, UnrealCanvasJson::ReadNumber(Live, TEXT("timestamp")).Get(0.0));
	}

	return Newest;
}

bool UnrealCanvasContainerDisplay::HasGridContent(
	const TSharedPtr<FJsonObject>& NodeJson,
	const FCanvasLookup& Lookup,
	const FUnrealCanvasNodeKindManifest* Manifest,
	int32 Depth,
	TSet<FString>* OutMissingCanvasIds)
{
	if (!NodeJson.IsValid() || IsExcludedKind(NodeJson, Manifest))
	{
		return false;
	}

	if (HasOwnContent(NodeJson))
	{
		return true;
	}

	const FString ChildCanvasId = UnrealCanvasChildCanvas::ResolveLiveId(NodeJson);
	if (ChildCanvasId.IsEmpty())
	{
		return false;
	}

	// A wired container earns its cell from the inner producer's content, not its own.
	const FResult Resolved = Resolve(NodeJson, Lookup, DefaultMaxDepth);
	NoteMissing(Resolved, OutMissingCanvasIds);
	if (Resolved.IsResolved() && HasOwnContent(Resolved.SourceNode))
	{
		return true;
	}

	// An UNWIRED container earns one from anything under it, because that is what its cell will draw:
	// a mini-grid of the same content, one level down.
	if (Depth < MaxNestedGridDepth)
	{
		const TSharedPtr<FJsonObject> Child = Lookup(ChildCanvasId);
		if (!Child.IsValid())
		{
			if (OutMissingCanvasIds)
			{
				OutMissingCanvasIds->Add(ChildCanvasId);
			}
		}
		else
		{
			for (const TSharedPtr<FJsonObject>& Inner : ReadObjectArray(Child, TEXT("nodes")))
			{
				if (HasGridContent(Inner, Lookup, Manifest, Depth + 1, OutMissingCanvasIds))
				{
					return true;
				}
			}
		}
	}

	return false;
}

UnrealCanvasContainerDisplay::FGridResolution UnrealCanvasContainerDisplay::ResolveGrid(
	const FString& ChildCanvasId,
	const FCanvasLookup& Lookup,
	const FUnrealCanvasNodeKindManifest* Manifest,
	int32 Depth)
{
	FGridResolution Out;

	if (ChildCanvasId.IsEmpty())
	{
		return Out;
	}

	const TSharedPtr<FJsonObject> Child = Lookup(ChildCanvasId);
	if (!Child.IsValid())
	{
		Out.MissingCanvasIds.Add(ChildCanvasId);
		return Out;
	}

	struct FRanked
	{
		FGridCell Cell;
		double Recency = 0.0;
		int32 Order = 0;
	};

	TArray<FRanked> Ranked;

	// Filter first, THEN number: the web maps over the already-filtered array, so its tie-break index
	// counts eligible nodes and not document positions. Numbering before the filter would break ties
	// the other way round on any canvas holding a skipped node between two same-timestamped ones.
	int32 Order = 0;
	for (const TSharedPtr<FJsonObject>& Node : ReadObjectArray(Child, TEXT("nodes")))
	{
		if (!HasGridContent(Node, Lookup, Manifest, Depth, &Out.MissingCanvasIds))
		{
			continue;
		}

		FGridCell Cell;
		Cell.Node = Node;
		Cell.CanvasId = ChildCanvasId;
		Cell.NodeId = UnrealCanvasJson::ReadString(Node, TEXT("id"));

		// Defaults, so a non-container cell needs no special case downstream: it displays itself.
		Cell.DisplayNode = Node;
		Cell.DisplayCanvasId = ChildCanvasId;
		Cell.DisplayNodeId = Cell.NodeId;

		const FString NestedCanvasId = UnrealCanvasChildCanvas::ResolveLiveId(Node);
		if (!NestedCanvasId.IsEmpty())
		{
			const FResult Resolved = Resolve(Node, Lookup, DefaultMaxDepth);
			NoteMissing(Resolved, &Out.MissingCanvasIds);
			if (Resolved.IsResolved())
			{
				// Hopped whether or not the producer has content yet, matching `resolveDisplayNode`.
				// A wired container that has produced nothing shows the producer's empty state, which is
				// the same empty state any other node would show -- not the container's blank snapshot.
				Cell.DisplayNode = Resolved.SourceNode;
				Cell.DisplayCanvasId = Resolved.SourceCanvasId;
				Cell.DisplayNodeId = Resolved.SourceNodeId;
			}

			// The widget's gate, mirrored: a grid at this depth may host mini-grids iff Depth is still
			// under the cap; the mini-grid itself is then a grid at Depth + 1.
			if (Depth < MaxNestedGridDepth)
			{
				Cell.NestedCanvasId = NestedCanvasId;
			}
		}

		FRanked Entry;
		Entry.Recency = FMath::Max(NodeRecency(Node), NodeRecency(Cell.DisplayNode));
		Entry.Order = Order++;
		Entry.Cell = MoveTemp(Cell);
		Ranked.Add(MoveTemp(Entry));
	}

	// Stable is redundant given the explicit Order tie-break, and kept anyway: the comparator is the
	// thing most likely to be edited later, and StableSort makes an incomplete one degrade to document
	// order instead of to whatever introsort's partitioning happened to do on this platform.
	Ranked.StableSort([](const FRanked& A, const FRanked& B)
	{
		return A.Recency != B.Recency ? A.Recency > B.Recency : A.Order < B.Order;
	});

	const int32 CellCount = FMath::Min(Ranked.Num(), MaxGridCells);
	Out.Cells.Reserve(CellCount);
	for (int32 Index = 0; Index < CellCount; ++Index)
	{
		Out.Cells.Add(MoveTemp(Ranked[Index].Cell));
	}

	return Out;
}

FIntPoint UnrealCanvasContainerDisplay::ChooseGridLayout(int32 CellCount, float Aspect)
{
	// Transliterated from `chooseLayout` in `SubcanvasSummaryGrid.tsx`. The thresholds are authored
	// judgement, not arithmetic, so they are copied rather than derived.
	if (CellCount <= 1)
	{
		return FIntPoint(1, 1);
	}
	if (CellCount == 2)
	{
		return Aspect >= 1.f ? FIntPoint(2, 1) : FIntPoint(1, 2);
	}
	if (CellCount == 3)
	{
		return Aspect >= 1.4f ? FIntPoint(3, 1) : FIntPoint(2, 2);
	}
	if (CellCount == 4)
	{
		return FIntPoint(2, 2);
	}
	return Aspect >= 1.f ? FIntPoint(3, 2) : FIntPoint(2, 3);
}
