// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasNodeClipboard.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasJsonRead.h"
#include "UnrealCanvasNodeKindManifest.h"
#include "UnrealCanvasNodeMint.h"

namespace
{
	/** The web's node footprint fallback, kind-independent (`frameContainment.DEFAULT_NODE_W/H`). */
	constexpr float DefaultNodeWidth = 240.f;
	constexpr float DefaultNodeHeight = 300.f;

	// A document array field's object entries, from UnrealCanvasJson (UnrealCanvasJsonRead.h).
	using UnrealCanvasJson::ReadObjectArray;

	struct FRect
	{
		float X = 0.f;
		float Y = 0.f;
		float Width = 0.f;
		float Height = 0.f;

		float Right() const { return X + Width; }
		float Bottom() const { return Y + Height; }
	};

	/** Standard AABB overlap: neither interior is fully to one side of the other. */
	bool RectsOverlap(const FRect& A, const FRect& B)
	{
		return A.X < B.Right() && A.Right() > B.X && A.Y < B.Bottom() && A.Bottom() > B.Y;
	}

	/**
	 * A node's footprint for the placement probe.
	 *
	 * Stored size first, then the kind's manifest default, then the web's 240x300. The middle step is
	 * not in the web's `nodeRect` and does not disagree with it: UnrealCanvasNodeMint::MakeNode writes
	 * `width`/`height` onto every node whose kind declares defaults, so for any node either UI minted
	 * the stored value is already the kind default and the two rules give the same number. It matters
	 * only for a node written by something that skipped them, where guessing the kind's own default
	 * beats guessing 240x300.
	 *
	 * Placement is only ever compared against other placements, so a footprint that is wrong by a few
	 * pixels moves a pasted cluster slightly -- it cannot produce a wrong document.
	 */
	FRect NodeRect(const TSharedPtr<FJsonObject>& Node, const FUnrealCanvasNodeKindManifest& Manifest)
	{
		FRect Rect;
		const TSharedPtr<FJsonObject>* Position = nullptr;
		if (Node.IsValid() && Node->TryGetObjectField(TEXT("position"), Position) && Position)
		{
			Rect.X = static_cast<float>(UnrealCanvasJson::ReadNumber(*Position, TEXT("x")).Get(0.0));
			Rect.Y = static_cast<float>(UnrealCanvasJson::ReadNumber(*Position, TEXT("y")).Get(0.0));
		}

		const FUnrealCanvasNodeKind* Kind = Manifest.FindKind(FName(*UnrealCanvasJson::ReadString(Node, TEXT("kind"))));
		const float KindWidth = (Kind && Kind->DefaultWidth > 0.f) ? Kind->DefaultWidth : DefaultNodeWidth;
		const float KindHeight = (Kind && Kind->DefaultHeight > 0.f) ? Kind->DefaultHeight : DefaultNodeHeight;

		Rect.Width = static_cast<float>(UnrealCanvasJson::ReadNumber(Node, TEXT("width")).Get(KindWidth));
		Rect.Height = static_cast<float>(UnrealCanvasJson::ReadNumber(Node, TEXT("height")).Get(KindHeight));
		return Rect;
	}

	/** True when this edge has both ends inside the selection. */
	bool EdgeIsInternal(const TSharedPtr<FJsonObject>& Edge, const TSet<FString>& NodeIds)
	{
		return NodeIds.Contains(UnrealCanvasJson::ReadString(Edge, TEXT("sourceNodeId")))
			&& NodeIds.Contains(UnrealCanvasJson::ReadString(Edge, TEXT("targetNodeId")));
	}

	/** The one process-wide clipboard. See UnrealCanvasNodeClipboard::Set. */
	UnrealCanvasNodeClipboard::FPayload& Clipboard()
	{
		static UnrealCanvasNodeClipboard::FPayload Payload;
		return Payload;
	}
}

namespace UnrealCanvasNodeClipboard
{
	FPayload Gather(const FUnrealCanvasBoardDoc& Doc, const TSet<FString>& NodeIds)
	{
		FPayload Payload;
		if (!Doc.IsLoaded() || NodeIds.Num() == 0)
		{
			return Payload;
		}

		Payload.CanvasId = UnrealCanvasJson::ReadString(Doc.GetRoot(), TEXT("id"));

		// Document order rather than selection order: nothing reads `nodes[]` order, but a paste that
		// reshuffles it produces a document whose diff against the original touches every node after the
		// first pasted one, and the round-trip contract is that an edit changes the least it can.
		TSet<FString> Present;
		for (const TSharedPtr<FJsonObject>& Node : ReadObjectArray(Doc.GetRoot(), TEXT("nodes")))
		{
			const FString Id = UnrealCanvasJson::ReadString(Node, TEXT("id"));
			if (Id.IsEmpty() || !NodeIds.Contains(Id))
			{
				continue;
			}
			Present.Add(Id);
			Payload.Nodes.Add(UnrealCanvasJson::CloneObject(Node));
		}

		for (const TSharedPtr<FJsonObject>& Edge : ReadObjectArray(Doc.GetRoot(), TEXT("edges")))
		{
			if (EdgeIsInternal(Edge, Present))
			{
				Payload.Edges.Add(UnrealCanvasJson::CloneObject(Edge));
			}
		}

		return Payload;
	}

	FPasteResult Paste(
		const FPayload& Payload,
		const FUnrealCanvasBoardDoc& DestDoc,
		const FUnrealCanvasNodeKindManifest& Manifest,
		TOptional<FIntPoint> Cursor)
	{
		FPasteResult Result;
		if (!Payload.IsValid())
		{
			return Result;
		}

		// ── Placement ────────────────────────────────────────────────────────────
		// The cluster moves as a unit so every node keeps its position relative to the others; only its
		// bounding-box top-left is chosen. Transliterated from clonePastedNodes.ts, including the
		// fallbacks, because a paraphrase of a placement rule is a rule that lands somewhere else.
		FRect Source = NodeRect(Payload.Nodes[0], Manifest);
		float MinX = Source.X, MinY = Source.Y, MaxX = Source.Right(), MaxY = Source.Bottom();
		for (int32 Index = 1; Index < Payload.Nodes.Num(); ++Index)
		{
			const FRect Rect = NodeRect(Payload.Nodes[Index], Manifest);
			MinX = FMath::Min(MinX, Rect.X);
			MinY = FMath::Min(MinY, Rect.Y);
			MaxX = FMath::Max(MaxX, Rect.Right());
			MaxY = FMath::Max(MaxY, Rect.Bottom());
		}

		const float ClusterW = MaxX - MinX;
		const float ClusterH = MaxY - MinY;

		// No cursor is the duplicate gesture: take the right-of-source slot outright, and do not probe.
		// See the header on why duplicate must not inherit paste's land-on-top fallback.
		//
		// The two gestures *branch* rather than the reroute below carrying a `Cursor.IsSet() &&`
		// conjunct, because that conjunct is unreachable-false: a duplicate anchors PlaceGap to the
		// right of the source bbox, so its cluster can never overlap that bbox and the probe would not
		// have run anyway. A guard that cannot be exercised is a guard a later edit deletes with every
		// test still green -- measured, by deleting it and watching UnrealCanvas.NodeClipboard.Placement pass.
		// Branching makes "duplicate does not probe" a property of the shape rather than a condition
		// nothing defends.
		FVector2f Anchor(MaxX + PlaceGap, MinY);
		if (Cursor.IsSet())
		{
			Anchor = FVector2f(Cursor->X + PasteMargin, Cursor->Y + PasteMargin);

			// Pasting while the cursor is still over what was copied would stack the copy on
			// its original. Reroute to PlaceGap right of source, or below if right is occupied, or accept
			// the on-top result rather than hunt for any free space at all -- landing somewhere far away
			// is worse than landing where the user pointed.
			const FRect SourceBbox{ MinX, MinY, ClusterW, ClusterH };
			const FRect CursorBbox{ Anchor.X, Anchor.Y, ClusterW, ClusterH };
			if (RectsOverlap(CursorBbox, SourceBbox))
			{
				TSet<FString> SourceIds;
				for (const TSharedPtr<FJsonObject>& Node : Payload.Nodes)
				{
					SourceIds.Add(UnrealCanvasJson::ReadString(Node, TEXT("id")));
				}

				// The copied nodes are not occupants of the slot being probed: on a same-canvas paste they
				// are what the cluster is being moved away from, and on a cross-canvas paste they are not
				// here at all. Either way only OTHER nodes on the destination can block it.
				TArray<FRect> Neighbours;
				for (const TSharedPtr<FJsonObject>& Node : ReadObjectArray(DestDoc.GetRoot(), TEXT("nodes")))
				{
					if (!SourceIds.Contains(UnrealCanvasJson::ReadString(Node, TEXT("id"))))
					{
						Neighbours.Add(NodeRect(Node, Manifest));
					}
				}

				auto Fits = [&Neighbours](const FRect& Bbox)
				{
					return !Neighbours.ContainsByPredicate(
						[&Bbox](const FRect& Other) { return RectsOverlap(Bbox, Other); });
				};

				const FRect TryRight{ MaxX + PlaceGap, MinY, ClusterW, ClusterH };
				const FRect TryBelow{ MinX, MaxY + PlaceGap, ClusterW, ClusterH };
				if (Fits(TryRight))
				{
					Anchor = FVector2f(TryRight.X, TryRight.Y);
				}
				else if (Fits(TryBelow))
				{
					Anchor = FVector2f(TryBelow.X, TryBelow.Y);
				}
			}
		}

		Result.Anchor = FIntPoint(FMath::RoundToInt(Anchor.X), FMath::RoundToInt(Anchor.Y));
		const float Dx = Anchor.X - MinX;
		const float Dy = Anchor.Y - MinY;

		// ── Re-minting ───────────────────────────────────────────────────────────
		const TMap<FString, EUnrealCanvasDuplicationVerb>& Policy = Manifest.GetDuplicationPolicy();
		TMap<FString, FString> NodeIdMap;

		// One pin remap PER NODE. Pin ids are only unique within a node -- copy two textInput
		// nodes and both carry the literal "textinput-output" -- so a single flat map would be
		// last-writer-wins and every remapped edge would resolve onto whichever clone was minted last.
		TMap<FString, TMap<FString, FString>> PinRemapByNode;

		for (const TSharedPtr<FJsonObject>& Node : Payload.Nodes)
		{
			const FString SourceId = UnrealCanvasJson::ReadString(Node, TEXT("id"));
			const FRect Rect = NodeRect(Node, Manifest);

			TMap<FString, FString> PinRemap;
			FText Refusal;
			const UnrealCanvasNodeMint::FMintedNode Minted = UnrealCanvasNodeMint::Reminted(
				Node,
				Manifest.FindKind(FName(*UnrealCanvasJson::ReadString(Node, TEXT("kind")))),
				Policy,
				FMath::RoundToInt(Rect.X + Dx),
				FMath::RoundToInt(Rect.Y + Dy),
				PinRemap,
				Refusal);

			if (!Minted.IsValid())
			{
				// Deduplicated: copying three subgraph nodes produces one message per node, and the same
				// sentence three times on a status line reads like three different problems.
				if (!Refusal.IsEmpty()
					&& !Result.Refusals.ContainsByPredicate(
						[&Refusal](const FText& Seen) { return Seen.EqualTo(Refusal); }))
				{
					Result.Refusals.Add(Refusal);
				}
				continue;
			}

			NodeIdMap.Add(SourceId, Minted.NodeId);
			PinRemapByNode.Add(SourceId, MoveTemp(PinRemap));
			Result.Nodes.Add(FPastedNode{ Minted.NodeJson, SourceId, Minted.NodeId });
		}

		// ── Edges ────────────────────────────────────────────────────────────────
		// ABSENT FROM THE REMAP MEANS UNCHANGED, not "drop the edge". Reminted records only the pin ids it
		// actually re-minted, and it deliberately KEEPS the ids a kind fixes (the reroute's "in"/"out",
		// a typed constant's "value"), so a wire between two kind-fixed pins has nothing in either remap
		// and is still a wire.
		auto ResolvePin = [&PinRemapByNode](const FString& NodeId, const FString& PinId, FString& OutPinId)
		{
			const TMap<FString, FString>* Remap = PinRemapByNode.Find(NodeId);
			if (!Remap)
			{
				return false; // Node was refused or is not in the payload.
			}
			const FString* Remapped = Remap->Find(PinId);
			OutPinId = Remapped ? *Remapped : PinId;
			return !OutPinId.IsEmpty();
		};

		for (const TSharedPtr<FJsonObject>& Edge : Payload.Edges)
		{
			const FString OldSourceNode = UnrealCanvasJson::ReadString(Edge, TEXT("sourceNodeId"));
			const FString OldTargetNode = UnrealCanvasJson::ReadString(Edge, TEXT("targetNodeId"));
			const FString* NewSourceNode = NodeIdMap.Find(OldSourceNode);
			const FString* NewTargetNode = NodeIdMap.Find(OldTargetNode);
			if (!NewSourceNode || !NewTargetNode)
			{
				continue;
			}

			FLink Link;
			if (!ResolvePin(OldSourceNode, UnrealCanvasJson::ReadString(Edge, TEXT("sourcePinId")), Link.SourcePinId)
				|| !ResolvePin(OldTargetNode, UnrealCanvasJson::ReadString(Edge, TEXT("targetPinId")), Link.TargetPinId))
			{
				continue;
			}
			Link.SourceNodeId = *NewSourceNode;
			Link.TargetNodeId = *NewTargetNode;

			// A wire identical to one already planned is not a second wire, and planning it would be
			// planning a fiction: `UEdGraphPin::MakeLinkTo` opens with `if (!LinkedTo.Contains(ToPin))`,
			// so the engine's pin model cannot hold the same link twice and the second MakeLinkTo is a
			// silent no-op. The document is then written FROM `LinkedTo` (CommitPinLinks), so it gets one
			// edge whatever this array says.
			//
			// Real, not hypothetical: this corpus has a canvas carrying the same wire twice, which is
			// legal in the web UI's edge array. Copying that pair reported "2 wires" and produced one --
			// found by clipboard-check comparing the reported count against the document's own delta.
			// So a paste NORMALISES duplicate wires away, and saying so here is the only way the number
			// the user is shown can be true.
			if (!Result.Links.Contains(Link))
			{
				Result.Links.Add(MoveTemp(Link));
			}
		}

		return Result;
	}

	void Set(FPayload Payload)
	{
		Clipboard() = MoveTemp(Payload);
	}

	const FPayload& Get()
	{
		return Clipboard();
	}
}
