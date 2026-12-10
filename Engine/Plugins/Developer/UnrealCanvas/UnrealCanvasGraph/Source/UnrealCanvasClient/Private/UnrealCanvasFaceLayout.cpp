// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasFaceLayout.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	/** Reads a number field into an optional, leaving it unset when the field is absent or not a
	 *  number. Unset is meaningful here -- it is "this axis fills" -- so a 0 default would silently
	 *  turn a filling tile into a zero-sized one. */
	TOptional<float> OptionalNumber(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field)
	{
		double Value = 0.0;
		if (Object.IsValid() && Object->TryGetNumberField(Field, Value))
		{
			return static_cast<float>(Value);
		}
		return TOptional<float>();
	}

	/** Same, undemoted. The sizing fields are float because they are Slate geometry; a slider's
	 *  min/max/step is a PARAM bound, and FUnrealCanvasParamSpec carries those as double -- narrowing here
	 *  would make an author's override and the spec's own bound two different numeric types for the
	 *  same quantity. */
	TOptional<double> OptionalDouble(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field)
	{
		double Value = 0.0;
		if (Object.IsValid() && Object->TryGetNumberField(Field, Value))
		{
			return Value;
		}
		return TOptional<double>();
	}

	/** `tile` / `triggerTile` sub-object, or null. */
	TSharedPtr<FJsonObject> GetSubObject(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field)
	{
		const TSharedPtr<FJsonObject>* Sub = nullptr;
		return (Object.IsValid() && Object->TryGetObjectField(Field, Sub)) ? *Sub : nullptr;
	}

	bool GetBoolField(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field)
	{
		bool bValue = false;
		return Object.IsValid() && Object->TryGetBoolField(Field, bValue) && bValue;
	}
}

// ── Refs and tree ────────────────────────────────────────────────────────────

FString FUnrealCanvasFaceTileRef::Key() const
{
	switch (Kind)
	{
	case EUnrealCanvasFaceRefKind::Trigger: return FString::Printf(TEXT("trigger:%s"), *Id);
	case EUnrealCanvasFaceRefKind::Preview: return FString::Printf(TEXT("preview:%s"), *Id);
	default:                          return FString::Printf(TEXT("node:%s"), *Id);
	}
}

TSharedPtr<FUnrealCanvasFaceLayoutNode> FUnrealCanvasFaceLayoutNode::MakeLeaf(const FUnrealCanvasFaceTileRef& InRef)
{
	TSharedRef<FUnrealCanvasFaceLayoutNode> Leaf = MakeShared<FUnrealCanvasFaceLayoutNode>();
	Leaf->bLeaf = true;
	Leaf->Ref = InRef;
	return Leaf;
}

TSharedPtr<FUnrealCanvasFaceLayoutNode> FUnrealCanvasFaceLayoutNode::FromJson(const TSharedPtr<FJsonValue>& Value)
{
	const TSharedPtr<FJsonObject>* ObjectPtr = nullptr;
	if (!Value.IsValid() || !Value->TryGetObject(ObjectPtr) || !ObjectPtr)
	{
		return nullptr;
	}
	const TSharedPtr<FJsonObject>& Object = *ObjectPtr;

	FString Type;
	Object->TryGetStringField(TEXT("type"), Type);

	if (Type == TEXT("leaf"))
	{
		const TSharedPtr<FJsonObject> RefObject = GetSubObject(Object, TEXT("ref"));
		if (!RefObject.IsValid())
		{
			return nullptr;
		}

		FString RefKind;
		RefObject->TryGetStringField(TEXT("kind"), RefKind);

		FUnrealCanvasFaceTileRef Ref;
		if (RefKind == TEXT("preview"))
		{
			Ref.Kind = EUnrealCanvasFaceRefKind::Preview;
			RefObject->TryGetStringField(TEXT("pinId"), Ref.Id);
		}
		else
		{
			// Anything that is not a preview keys on a node id. Defaulting the KIND rather than the
			// id, so a ref kind added to the web schema later still lands on the right node instead
			// of on an empty slot -- it degrades to the node's tile, which is the honest fallback.
			Ref.Kind = (RefKind == TEXT("trigger")) ? EUnrealCanvasFaceRefKind::Trigger : EUnrealCanvasFaceRefKind::Node;
			RefObject->TryGetStringField(TEXT("nodeId"), Ref.Id);
		}

		return Ref.Id.IsEmpty() ? nullptr : MakeLeaf(Ref);
	}

	if (Type != TEXT("split"))
	{
		return nullptr;
	}

	FString Direction;
	Object->TryGetStringField(TEXT("direction"), Direction);

	TSharedRef<FUnrealCanvasFaceLayoutNode> Split = MakeShared<FUnrealCanvasFaceLayoutNode>();
	Split->bLeaf = false;
	Split->Direction = (Direction == TEXT("row")) ? EUnrealCanvasFaceAxis::Row : EUnrealCanvasFaceAxis::Column;

	const TArray<TSharedPtr<FJsonValue>>* Children = nullptr;
	if (Object->TryGetArrayField(TEXT("children"), Children) && Children)
	{
		for (const TSharedPtr<FJsonValue>& ChildValue : *Children)
		{
			const TSharedPtr<FJsonObject>* ChildObject = nullptr;
			if (!ChildValue.IsValid() || !ChildValue->TryGetObject(ChildObject) || !ChildObject)
			{
				continue;
			}

			FUnrealCanvasFaceChild Child;
			double Weight = 1.0;
			if ((*ChildObject)->TryGetNumberField(TEXT("weight"), Weight))
			{
				Child.Weight = static_cast<float>(Weight);
			}
			Child.Node = FromJson((*ChildObject)->TryGetField(TEXT("node")));
			if (Child.Node.IsValid())
			{
				Split->Children.Add(MoveTemp(Child));
			}
		}
	}

	// A split with nothing under it is not a layout. Collapsing a one-child split keeps the tree
	// canonical, so the solver never has to reason about a split that does not actually divide.
	if (Split->Children.Num() == 0)
	{
		return nullptr;
	}
	if (Split->Children.Num() == 1)
	{
		return Split->Children[0].Node;
	}
	return Split;
}

TSharedPtr<FJsonValue> FUnrealCanvasFaceLayoutNode::ToJson(const TSharedPtr<FUnrealCanvasFaceLayoutNode>& Node)
{
	if (!Node.IsValid())
	{
		return MakeShared<FJsonValueNull>();
	}

	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();

	if (Node->bLeaf)
	{
		TSharedRef<FJsonObject> RefObject = MakeShared<FJsonObject>();
		switch (Node->Ref.Kind)
		{
		case EUnrealCanvasFaceRefKind::Preview:
			RefObject->SetStringField(TEXT("kind"), TEXT("preview"));
			RefObject->SetStringField(TEXT("pinId"), Node->Ref.Id);
			break;
		case EUnrealCanvasFaceRefKind::Trigger:
			RefObject->SetStringField(TEXT("kind"), TEXT("trigger"));
			RefObject->SetStringField(TEXT("nodeId"), Node->Ref.Id);
			break;
		default:
			RefObject->SetStringField(TEXT("kind"), TEXT("node"));
			RefObject->SetStringField(TEXT("nodeId"), Node->Ref.Id);
			break;
		}
		Object->SetStringField(TEXT("type"), TEXT("leaf"));
		Object->SetObjectField(TEXT("ref"), RefObject);
		return MakeShared<FJsonValueObject>(Object);
	}

	Object->SetStringField(TEXT("type"), TEXT("split"));
	Object->SetStringField(TEXT("direction"), Node->Direction == EUnrealCanvasFaceAxis::Row ? TEXT("row") : TEXT("column"));

	TArray<TSharedPtr<FJsonValue>> Children;
	Children.Reserve(Node->Children.Num());
	for (const FUnrealCanvasFaceChild& Child : Node->Children)
	{
		if (!Child.Node.IsValid())
		{
			continue;
		}
		TSharedRef<FJsonObject> ChildObject = MakeShared<FJsonObject>();
		ChildObject->SetNumberField(TEXT("weight"), Child.Weight);
		ChildObject->SetField(TEXT("node"), ToJson(Child.Node));
		Children.Add(MakeShared<FJsonValueObject>(ChildObject));
	}
	Object->SetArrayField(TEXT("children"), Children);

	return MakeShared<FJsonValueObject>(Object);
}

void FUnrealCanvasFaceLayoutNode::CollectLeafRefs(TArray<FUnrealCanvasFaceTileRef>& Out) const
{
	if (bLeaf)
	{
		Out.Add(Ref);
		return;
	}
	for (const FUnrealCanvasFaceChild& Child : Children)
	{
		if (Child.Node.IsValid())
		{
			Child.Node->CollectLeafRefs(Out);
		}
	}
}

void FUnrealCanvasFaceTile::CollectOwnedRefs(TArray<FUnrealCanvasFaceTileRef>& Out) const
{
	if (!bTriggerOnly)
	{
		Out.Add(FUnrealCanvasFaceTileRef{ EUnrealCanvasFaceRefKind::Node, NodeId });
	}
	if (bTrigger)
	{
		Out.Add(FUnrealCanvasFaceTileRef{ EUnrealCanvasFaceRefKind::Trigger, NodeId });
	}
}

// ── Reading a face off a node ────────────────────────────────────────────────

namespace
{
	/**
	 * Builds a layout from legacy grid placement, for a workflow that was never opened in the face
	 * designer. Tiles group into bands by starting row, each band becomes a row, and the bands stack.
	 *
	 * An approximation on purpose -- an arbitrary grid (offset spans, pinwheels) collapses to a
	 * column of rows. The web reader makes the same approximation and for the same reason: the wizard
	 * that wrote these grids laid them out as stacks and simple rows in practice, and a face the
	 * author has since touched carries an authored tree that never reaches this path.
	 */
	TSharedPtr<FUnrealCanvasFaceLayoutNode> GridToLayout(
		const TArray<FUnrealCanvasFaceTile>& Tiles,
		const TArray<FString>& PreviewPinIds)
	{
		struct FPlaced
		{
			FUnrealCanvasFaceTileRef Ref;
			int32 Row = 0;
			int32 Col = 0;
			int32 RowSpan = 1;
			int32 ColSpan = 1;
		};

		TArray<FPlaced> Placed;
		for (const FUnrealCanvasFaceTile& Tile : Tiles)
		{
			if (!Tile.bPlaced)
			{
				continue;
			}
			TArray<FUnrealCanvasFaceTileRef> Refs;
			Tile.CollectOwnedRefs(Refs);
			for (const FUnrealCanvasFaceTileRef& Ref : Refs)
			{
				Placed.Add(FPlaced{ Ref, Tile.GridRow, Tile.GridCol, FMath::Max(1, Tile.GridRowSpan), FMath::Max(1, Tile.GridColSpan) });
			}
		}

		// Previews carry their own grid placement in the document, but nothing here has read it: the
		// only workflows that reach this migration are pre-designer ones, and those predate input
		// previews entirely. They are appended as a trailing band so they are never simply lost.
		for (const FString& PinId : PreviewPinIds)
		{
			Placed.Add(FPlaced{ FUnrealCanvasFaceTileRef{ EUnrealCanvasFaceRefKind::Preview, PinId }, MAX_int32, 0, 1, 1 });
		}

		if (Placed.Num() == 0)
		{
			return nullptr;
		}
		if (Placed.Num() == 1)
		{
			return FUnrealCanvasFaceLayoutNode::MakeLeaf(Placed[0].Ref);
		}

		TArray<int32> BandRows;
		TMap<int32, TArray<const FPlaced*>> ByRow;
		for (const FPlaced& P : Placed)
		{
			TArray<const FPlaced*>& Band = ByRow.FindOrAdd(P.Row);
			if (Band.Num() == 0)
			{
				BandRows.Add(P.Row);
			}
			Band.Add(&P);
		}
		BandRows.Sort();

		TArray<FUnrealCanvasFaceChild> Bands;
		for (const int32 Row : BandRows)
		{
			TArray<const FPlaced*>& Band = ByRow[Row];
			Band.Sort([](const FPlaced& A, const FPlaced& B) { return A.Col < B.Col; });

			int32 BandHeight = 1;
			for (const FPlaced* P : Band)
			{
				BandHeight = FMath::Max(BandHeight, P->RowSpan);
			}

			FUnrealCanvasFaceChild BandChild;
			BandChild.Weight = static_cast<float>(BandHeight);
			if (Band.Num() == 1)
			{
				BandChild.Node = FUnrealCanvasFaceLayoutNode::MakeLeaf(Band[0]->Ref);
			}
			else
			{
				TSharedRef<FUnrealCanvasFaceLayoutNode> RowSplit = MakeShared<FUnrealCanvasFaceLayoutNode>();
				RowSplit->Direction = EUnrealCanvasFaceAxis::Row;
				for (const FPlaced* P : Band)
				{
					RowSplit->Children.Add(FUnrealCanvasFaceChild{ static_cast<float>(FMath::Max(1, P->ColSpan)),
						FUnrealCanvasFaceLayoutNode::MakeLeaf(P->Ref) });
				}
				BandChild.Node = RowSplit;
			}
			Bands.Add(MoveTemp(BandChild));
		}

		if (Bands.Num() == 1)
		{
			return Bands[0].Node;
		}

		TSharedRef<FUnrealCanvasFaceLayoutNode> Root = MakeShared<FUnrealCanvasFaceLayoutNode>();
		Root->Direction = EUnrealCanvasFaceAxis::Column;
		Root->Children = MoveTemp(Bands);
		return Root;
	}
}

FUnrealCanvasFace FUnrealCanvasFace::FromNodeJson(const TSharedPtr<FJsonObject>& NodeJson)
{
	return NodeJson.IsValid() ? FromParamsJson(GetSubObject(NodeJson, TEXT("params"))) : FUnrealCanvasFace();
}

FUnrealCanvasFace FUnrealCanvasFace::FromParamsString(const FString& ParamsJson)
{
	if (ParamsJson.IsEmpty())
	{
		return FUnrealCanvasFace();
	}

	TSharedPtr<FJsonObject> Params;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ParamsJson);
	if (!FJsonSerializer::Deserialize(Reader, Params) || !Params.IsValid())
	{
		// Unparseable reads as no face, deliberately: the holder is a UPROPERTY string that a user or a
		// migration can leave in any state, and a container whose face will not parse has to stay a
		// legible container rather than becoming a load error.
		return FUnrealCanvasFace();
	}

	return FromParamsJson(Params);
}

FUnrealCanvasFace FUnrealCanvasFace::FromParamsJson(const TSharedPtr<FJsonObject>& Params)
{
	FUnrealCanvasFace Face;
	if (!Params.IsValid())
	{
		return Face;
	}

	Params->TryGetStringField(TEXT("subgraphId"), Face.ChildCanvasId);

	const TArray<TSharedPtr<FJsonValue>>* Exposed = nullptr;
	if (Params->TryGetArrayField(TEXT("exposedNodes"), Exposed) && Exposed)
	{
		for (const TSharedPtr<FJsonValue>& Value : *Exposed)
		{
			const TSharedPtr<FJsonObject>* EntryPtr = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(EntryPtr) || !EntryPtr)
			{
				continue;
			}
			const TSharedPtr<FJsonObject>& Entry = *EntryPtr;

			FUnrealCanvasFaceTile Tile;
			Entry->TryGetStringField(TEXT("nodeId"), Tile.NodeId);
			if (Tile.NodeId.IsEmpty())
			{
				continue;
			}
			Entry->TryGetStringField(TEXT("label"), Tile.Label);

			FString Role;
			Entry->TryGetStringField(TEXT("role"), Role);
			Tile.bInputRole = (Role == TEXT("input"));
			// The role must be exactly "viewer", not merely not-"input". A trigger is stored as a flag
			// on a viewer entry so older readers degrade it to a plain result tile, and reading the
			// flag on any other role would resurrect it somewhere the web UI does not show it.
			Tile.bTrigger = (Role == TEXT("viewer")) && GetBoolField(Entry, TEXT("trigger"));

			const TSharedPtr<FJsonObject> TileSettings = GetSubObject(Entry, TEXT("tile"));
			Tile.bTriggerOnly = Tile.bTrigger && GetBoolField(TileSettings, TEXT("triggerOnly"));
			Tile.bHideLabel = GetBoolField(TileSettings, TEXT("hideLabel"));
			Tile.Width = OptionalNumber(TileSettings, TEXT("width"));
			Tile.Height = OptionalNumber(TileSettings, TEXT("height"));

			// Input-tile presentation. Read for every tile rather than gated on bInputRole, because the
			// role is re-authorable without rewriting `tile` and a model that only carries a setting for
			// the role it was parsed under would answer differently after a round trip through the
			// designer than it does on load.
			if (TileSettings.IsValid())
			{
				TileSettings->TryGetStringField(TEXT("control"), Tile.Control);
				TileSettings->TryGetStringField(TEXT("hintText"), Tile.HintText);
			}
			Tile.Min = OptionalDouble(TileSettings, TEXT("min"));
			Tile.Max = OptionalDouble(TileSettings, TEXT("max"));
			Tile.Step = OptionalDouble(TileSettings, TEXT("step"));

			const TSharedPtr<FJsonObject> TriggerSettings = GetSubObject(Entry, TEXT("triggerTile"));
			Tile.TriggerWidth = OptionalNumber(TriggerSettings, TEXT("width"));
			Tile.TriggerHeight = OptionalNumber(TriggerSettings, TEXT("height"));

			if (const TSharedPtr<FJsonObject> Position = GetSubObject(Entry, TEXT("gridPosition")))
			{
				double Row = 0.0;
				double Col = 0.0;
				// Both numbers or neither: the web filter requires both to be numbers before it counts
				// an entry as placed, and a half-written position is a corrupted entry either way.
				if (Position->TryGetNumberField(TEXT("row"), Row) && Position->TryGetNumberField(TEXT("col"), Col))
				{
					Tile.bPlaced = true;
					Tile.GridRow = static_cast<int32>(Row);
					Tile.GridCol = static_cast<int32>(Col);
				}
			}
			if (const TSharedPtr<FJsonObject> Span = GetSubObject(Entry, TEXT("gridSpan")))
			{
				double RowSpan = 1.0;
				double ColSpan = 1.0;
				Span->TryGetNumberField(TEXT("rowSpan"), RowSpan);
				Span->TryGetNumberField(TEXT("colSpan"), ColSpan);
				Tile.GridRowSpan = static_cast<int32>(RowSpan);
				Tile.GridColSpan = static_cast<int32>(ColSpan);
			}

			Face.Tiles.Add(MoveTemp(Tile));
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* Previews = nullptr;
	if (Params->TryGetArrayField(TEXT("exposedInputPreviews"), Previews) && Previews)
	{
		for (const TSharedPtr<FJsonValue>& Value : *Previews)
		{
			const TSharedPtr<FJsonObject>* EntryPtr = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(EntryPtr) || !EntryPtr)
			{
				continue;
			}
			FString PinId;
			if ((*EntryPtr)->TryGetStringField(TEXT("pinId"), PinId) && !PinId.IsEmpty())
			{
				Face.PreviewPinIds.Add(PinId);
			}
		}
	}

	// The PRESENCE of the key marks the workflow as authored, not its truthiness: a face emptied in
	// the designer stores an explicit null, and falling back to grid migration there would resurrect
	// tiles the author deliberately removed. Only a workflow that has never been authored migrates.
	if (Params->HasField(TEXT("faceLayout")))
	{
		Face.Layout = FUnrealCanvasFaceLayoutNode::FromJson(Params->TryGetField(TEXT("faceLayout")));
	}
	else
	{
		Face.Layout = GridToLayout(Face.Tiles, Face.PreviewPinIds);
	}

	return Face;
}

bool FUnrealCanvasFace::HasPlacedTiles() const
{
	return Tiles.ContainsByPredicate([](const FUnrealCanvasFaceTile& Tile) { return Tile.bPlaced; });
}

const FUnrealCanvasFaceTile* FUnrealCanvasFace::FindPlacedTile(const FString& NodeId) const
{
	return Tiles.FindByPredicate([&NodeId](const FUnrealCanvasFaceTile& Tile)
	{
		return Tile.bPlaced && Tile.NodeId == NodeId;
	});
}

const FUnrealCanvasFaceTile* FUnrealCanvasFace::FindTile(const FString& NodeId) const
{
	return Tiles.FindByPredicate([&NodeId](const FUnrealCanvasFaceTile& Tile) { return Tile.NodeId == NodeId; });
}

// ── Solver ───────────────────────────────────────────────────────────────────

TOptional<float> FUnrealCanvasFace::FixedLeafSize(const FUnrealCanvasFaceTileRef& Ref, EUnrealCanvasFaceAxis Axis) const
{
	if (Ref.Kind == EUnrealCanvasFaceRefKind::Preview)
	{
		return TOptional<float>();
	}
	// Deliberately NOT placement-filtered -- see FindTile. Naming a leaf in the layout is what puts it
	// on the face; `gridPosition` only decides whether the tile has content to draw in it.
	const FUnrealCanvasFaceTile* Tile = FindTile(Ref.Id);
	if (!Tile)
	{
		return TOptional<float>();
	}
	if (Ref.Kind == EUnrealCanvasFaceRefKind::Trigger)
	{
		return (Axis == EUnrealCanvasFaceAxis::Row) ? Tile->TriggerWidth : Tile->TriggerHeight;
	}
	return (Axis == EUnrealCanvasFaceAxis::Row) ? Tile->Width : Tile->Height;
}

float FUnrealCanvasFace::MinSize(const FUnrealCanvasFaceLayoutNode& Node, EUnrealCanvasFaceAxis Axis, float Gap) const
{
	if (Node.bLeaf)
	{
		const TOptional<float> Fixed = FixedLeafSize(Node.Ref, Axis);
		return (Fixed.IsSet() && Fixed.GetValue() > 0.f) ? Fixed.GetValue() : 0.f;
	}

	if (Node.Direction == Axis)
	{
		float Sum = 0.f;
		for (const FUnrealCanvasFaceChild& Child : Node.Children)
		{
			if (Child.Node.IsValid())
			{
				Sum += MinSize(*Child.Node, Axis, Gap);
			}
		}
		// The gaps only count once something under here actually demands space. A split whose every
		// child can squeeze to nothing takes its seams with it, so it requires NOTHING -- see the
		// header note for why this guard arrived late and what it is paired with on the web side.
		return Sum > 0.f ? Sum + Gap * FMath::Max(0, Node.Children.Num() - 1) : 0.f;
	}

	float Max = 0.f;
	for (const FUnrealCanvasFaceChild& Child : Node.Children)
	{
		if (Child.Node.IsValid())
		{
			Max = FMath::Max(Max, MinSize(*Child.Node, Axis, Gap));
		}
	}
	return Max;
}

bool FUnrealCanvasFace::CanGrow(const FUnrealCanvasFaceLayoutNode& Node, EUnrealCanvasFaceAxis Axis) const
{
	if (Node.bLeaf)
	{
		const TOptional<float> Fixed = FixedLeafSize(Node.Ref, Axis);
		return !(Fixed.IsSet() && Fixed.GetValue() > 0.f);
	}
	for (const FUnrealCanvasFaceChild& Child : Node.Children)
	{
		if (Child.Node.IsValid() && CanGrow(*Child.Node, Axis))
		{
			return true;
		}
	}
	return false;
}

TOptional<float> FUnrealCanvasFace::PinnedExtent(const FUnrealCanvasFaceLayoutNode& Node, EUnrealCanvasFaceAxis Axis, float Gap) const
{
	if (CanGrow(Node, Axis))
	{
		return TOptional<float>();
	}
	const float Px = MinSize(Node, Axis, Gap);
	return Px > 0.f ? TOptional<float>(Px) : TOptional<float>();
}

FVector2f FUnrealCanvasFace::FixedDemand(float Gap) const
{
	if (!Layout.IsValid())
	{
		return FVector2f::ZeroVector;
	}
	// Per-axis: an axis with no fixed content demands NOTHING, not even the inset, so an all-fill
	// face leaves a resize floor untouched rather than nudging it by the padding.
	auto AxisDemand = [this, Gap](EUnrealCanvasFaceAxis Axis)
	{
		const float Px = MinSize(*Layout, Axis, Gap);
		return Px > 0.f ? FMath::CeilToFloat(Px) + Gap * 2.f : 0.f;
	};
	return FVector2f(AxisDemand(EUnrealCanvasFaceAxis::Row), AxisDemand(EUnrealCanvasFaceAxis::Column));
}

FVector2f FUnrealCanvasFace::ScaleToFit(float Width, float Height, float Gap) const
{
	if (!Layout.IsValid())
	{
		return FVector2f(1.f, 1.f);
	}

	// An axis is scaled only when it is pinned, and it is pinned only when nothing under it can grow.
	// So the two paths are exclusive by construction: an axis either absorbs or scales, never both.
	auto AxisScale = [this, Gap](EUnrealCanvasFaceAxis Axis, float Avail)
	{
		const TOptional<float> Pin = PinnedExtent(*Layout, Axis, Gap);
		return (Pin.IsSet() && Pin.GetValue() > 0.f && Avail > 0.f) ? Avail / Pin.GetValue() : 1.f;
	};

	return FVector2f(
		AxisScale(EUnrealCanvasFaceAxis::Row, Width - Gap * 2.f),
		AxisScale(EUnrealCanvasFaceAxis::Column, Height - Gap * 2.f));
}

TMap<FString, FBox2f> FUnrealCanvasFace::SolveLeafRects(float Width, float Height, float Gap) const
{
	return SolveArrangement(Width, Height, Gap).LeafRects;
}

FUnrealCanvasFaceArrangement FUnrealCanvasFace::SolveArrangement(float Width, float Height, float Gap) const
{
	FUnrealCanvasFaceArrangement Arrangement;
	TMap<FString, FBox2f>& Out = Arrangement.LeafRects;
	if (!Layout.IsValid())
	{
		return Arrangement;
	}

	// The walk works in CONTENT space, with (0,0) at the inset corner; the inset is added back at the
	// end. That order is deliberate: it keeps the inset outside the scale-to-fit transform, exactly as
	// the web's padding sits outside its transform, so a scaled face keeps a constant margin instead of
	// a scaled one.
	//
	// Path is threaded through because a divider is named by the split it belongs to, and a split is
	// named by the child indices that reach it -- the same path SetWeightsAtPath takes.
	TFunction<void(const FUnrealCanvasFaceLayoutNode&, FVector2f, float, float, const TArray<int32>&)> Walk =
		[this, Gap, &Out, &Arrangement, &Walk](
			const FUnrealCanvasFaceLayoutNode& Node, FVector2f Origin, float W, float H, const TArray<int32>& Path)
	{
		if (Node.bLeaf)
		{
			// A fixed axis reports EXACTLY its authored px, never the space it was handed. Fixed means
			// fixed on both axes here: along the split it was handed its target anyway, and across it
			// the renderer pins the slot to the same px rather than stretching. Also covers a fixed leaf
			// at the ROOT, which never passes through the split path that hands children their targets.
			const TOptional<float> FixedW = FixedLeafSize(Node.Ref, EUnrealCanvasFaceAxis::Row);
			const TOptional<float> FixedH = FixedLeafSize(Node.Ref, EUnrealCanvasFaceAxis::Column);
			const FVector2f Size(
				FMath::Max(0.f, (FixedW.IsSet() && FixedW.GetValue() > 0.f) ? FixedW.GetValue() : W),
				FMath::Max(0.f, (FixedH.IsSet() && FixedH.GetValue() > 0.f) ? FixedH.GetValue() : H));
			Out.Add(Node.Ref.Key(), FBox2f(Origin, Origin + Size));
			return;
		}

		const bool bRow = Node.Direction == EUnrealCanvasFaceAxis::Row;
		const float Along = bRow ? W : H;
		const float Total = FMath::Max(0.f, Along - Gap * FMath::Max(0, Node.Children.Num() - 1));

		// Every child claims its required extent first (flex BASIS), then the growers share whatever is
		// left, by weight normalised over the growers alone -- a subtree that cannot use extra space
		// must not hoard any. The two are additive rather than exclusive: a subtree holding a fixed
		// tile AND a fill tile claims room for the fixed one and still grows for the other.
		TArray<float> Targets;
		TArray<float> GrowWeights;
		Targets.Reserve(Node.Children.Num());
		GrowWeights.Reserve(Node.Children.Num());

		float FixedSum = 0.f;
		float GrowTotal = 0.f;
		for (const FUnrealCanvasFaceChild& Child : Node.Children)
		{
			// Not only fixed tiles: MinSize also counts the gaps BETWEEN a split's children, so a
			// child that is itself a multi-child split claims its own seams as basis on top of
			// whatever is fixed under it. It claims nothing at all when nothing under it is fixed --
			// that guard is recent, and it is paired with the web (see MinSize's note).
			const float Target = Child.Node.IsValid() ? MinSize(*Child.Node, Node.Direction, Gap) : 0.f;

			// A fixed LEAF is the one thing that never grows. Anything else that contains a fill leaf
			// does, which is what keeps free space out of a group that has no way to absorb it.
			const bool bFixedLeaf = Child.Node.IsValid() && Child.Node->bLeaf && Target > 0.f;
			const bool bGrowable = !bFixedLeaf && Child.Node.IsValid() && CanGrow(*Child.Node, Node.Direction);
			const float GrowWeight = bGrowable ? FMath::Max(Child.Weight, 0.0001f) : 0.f;

			Targets.Add(Target);
			GrowWeights.Add(GrowWeight);
			FixedSum += Target;
			GrowTotal += GrowWeight;
		}

		// Clamped at zero, so an OVER-CONSTRAINED split (fixed content wider than the space it was
		// handed) overflows its parent rather than handing a child a negative extent. That is what the
		// browser does too: flex-shrink is off here, so the fixed children keep their px and the fill
		// children collapse to nothing. The fill leaves genuinely end up 0 wide, and that number has to
		// survive all the way into the arrangement -- a box panel would have floored them at their
		// content's desired size and pushed the overflow even further.
		const float Free = FMath::Max(0.f, Total - FixedSum);

		// Along the split the cursor advances by each child's extent plus one gap. Across it every child
		// inherits the parent's origin: a child pinned on the cross axis does not stretch and sits at the
		// axis start, which is `align-items: stretch` acting on a cross-sized item -- flex-start.
		float Cursor = bRow ? Origin.X : Origin.Y;
		for (int32 Index = 0; Index < Node.Children.Num(); ++Index)
		{
			const FUnrealCanvasFaceChild& Child = Node.Children[Index];
			const float Extent = Child.Node.IsValid()
				? Targets[Index] + (GrowTotal > 0.f ? (GrowWeights[Index] / GrowTotal) * Free : 0.f)
				: 0.f;

			if (Child.Node.IsValid())
			{
				const FVector2f ChildOrigin = bRow ? FVector2f(Cursor, Origin.Y) : FVector2f(Origin.X, Cursor);
				TArray<int32> ChildPath = Path;
				ChildPath.Add(Index);
				Walk(*Child.Node, ChildOrigin, bRow ? Extent : W, bRow ? H : Extent, ChildPath);
			}

			// The seam AFTER this child, which is the gap the cursor is about to skip. Recorded from the
			// cursor rather than from the neighbouring rects, so a zero-width fill leaf (an over-constrained
			// face has them) still gets its divider on the boundary the walk actually used.
			if (Index + 1 < Node.Children.Num())
			{
				FUnrealCanvasFaceDivider Divider;
				Divider.Path = Path;
				Divider.Index = Index;
				Divider.Axis = Node.Direction;
				Divider.SplitExtent = Along;
				Divider.Rect = bRow
					? FBox2f(FVector2f(Cursor + Extent, Origin.Y), FVector2f(Cursor + Extent + Gap, Origin.Y + H))
					: FBox2f(FVector2f(Origin.X, Cursor + Extent), FVector2f(Origin.X + W, Cursor + Extent + Gap));

				for (const FUnrealCanvasFaceChild& Sibling : Node.Children)
				{
					Divider.Weights.Add(Sibling.Weight);
				}

				// The web's `fixedInfos[i-1] || fixedInfos[i]` test, and `bFixedLeaf` above is already
				// exactly that predicate -- a child that is a LEAF with a nonzero target along this axis.
				// Reusing the computed array rather than re-deriving it keeps the grip and the layout
				// agreeing about which children are fixed.
				const bool bLeftFixed = Node.Children[Index].Node.IsValid()
					&& Node.Children[Index].Node->bLeaf && Targets[Index] > 0.f;
				const bool bRightFixed = Node.Children[Index + 1].Node.IsValid()
					&& Node.Children[Index + 1].Node->bLeaf && Targets[Index + 1] > 0.f;
				Divider.bAdjustable = !bLeftFixed && !bRightFixed;

				Arrangement.Dividers.Add(MoveTemp(Divider));
			}

			// Advanced even for a dropped child, because `Total` above charged a gap for it.
			Cursor += Extent + Gap;
		}
	};

	// The root insets by Gap on all four sides, matching the renderer.
	Walk(*Layout, FVector2f::ZeroVector, Width - Gap * 2.f, Height - Gap * 2.f, TArray<int32>());

	// Then the whole tree scales, for an axis on which everything is fixed. Applied here rather than
	// threaded through the walk because a scaled axis has no growers anywhere under it -- its extent is
	// targets and gaps all the way down -- so scaling the solved rects (offsets included, since every
	// offset is a sum of those same terms) is the same arithmetic, done once.
	const FVector2f Scale = ScaleToFit(Width, Height, Gap);
	const FVector2f Inset(Gap, Gap);
	for (TPair<FString, FBox2f>& Rect : Out)
	{
		Rect.Value.Min = Rect.Value.Min * Scale + Inset;
		Rect.Value.Max = Rect.Value.Max * Scale + Inset;
	}

	// Dividers ride the same transform -- they are positions in the same content space, so anything else
	// would put a grip somewhere the tiles are not. SplitExtent scales along its OWN axis, because a drag
	// converts pointer px into a fraction of it and the pointer is in post-scale space.
	for (FUnrealCanvasFaceDivider& Divider : Arrangement.Dividers)
	{
		Divider.Rect.Min = Divider.Rect.Min * Scale + Inset;
		Divider.Rect.Max = Divider.Rect.Max * Scale + Inset;
		Divider.SplitExtent *= (Divider.Axis == EUnrealCanvasFaceAxis::Row) ? Scale.X : Scale.Y;
	}

	return Arrangement;
}

TMap<FString, FVector2f> FUnrealCanvasFace::SolveLeafBoxes(float Width, float Height, float Gap) const
{
	TMap<FString, FVector2f> Out;
	for (const TPair<FString, FBox2f>& Rect : SolveLeafRects(Width, Height, Gap))
	{
		Out.Add(Rect.Key, Rect.Value.GetSize());
	}
	return Out;
}
