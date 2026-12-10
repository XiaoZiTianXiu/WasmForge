// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasBoardEdits.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasClientModule.h"
#include "UnrealCanvasJsonRead.h"
#include "UnrealCanvasNodeMint.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace UnrealCanvasBoardEdits
{

bool SetNodePosition(FUnrealCanvasBoardDoc& Doc, const FString& NodeId, int32 X, int32 Y)
{
	if (!Doc.IsLoaded() || NodeId.IsEmpty())
	{
		return false;
	}

	const TSharedPtr<FJsonObject> Node = Doc.FindNodeById(NodeId);
	if (!Node.IsValid())
	{
		return false;
	}

	// A node with no `position` at all is legal in the schema (the web UI treats a missing position as
	// the origin), so this creates the object rather than refusing -- otherwise such a node could be
	// dragged on screen and snap back on reload.
	TSharedPtr<FJsonObject> Position;
	const TSharedPtr<FJsonObject>* Existing = nullptr;
	if (Node->TryGetObjectField(TEXT("position"), Existing) && Existing)
	{
		Position = *Existing;
	}

	double StoredX = 0.0;
	double StoredY = 0.0;
	if (Position.IsValid())
	{
		Position->TryGetNumberField(TEXT("x"), StoredX);
		Position->TryGetNumberField(TEXT("y"), StoredY);

		// See the header: comparing the ROUNDED stored value is what keeps a merely-opened document
		// free of diffs. 412.7 and 413 are the same position to an editor that can only express ints,
		// and rewriting the fraction away would be a change the user did not ask for.
		if (FMath::RoundToInt(StoredX) == X && FMath::RoundToInt(StoredY) == Y)
		{
			return false;
		}
	}
	else
	{
		Position = MakeShared<FJsonObject>();
		Node->SetObjectField(TEXT("position"), Position);
	}

	Position->SetNumberField(TEXT("x"), static_cast<double>(X));
	Position->SetNumberField(TEXT("y"), static_cast<double>(Y));
	Doc.MarkDirty();
	return true;
}

bool SetNodeSize(FUnrealCanvasBoardDoc& Doc, const FString& NodeId, int32 Width, int32 Height)
{
	if (!Doc.IsLoaded() || NodeId.IsEmpty())
	{
		return false;
	}

	const TSharedPtr<FJsonObject> Node = Doc.FindNodeById(NodeId);
	if (!Node.IsValid())
	{
		return false;
	}

	// One axis at a time, because the two are independent in the document: a node the web sized only
	// horizontally is a real shape, and writing a height it never had would change how it lays out.
	auto WriteAxis = [&Node](const TCHAR* Field, int32 Value)
	{
		double Stored = 0.0;
		const bool bHas = Node->TryGetNumberField(Field, Stored);

		if (Value <= 0)
		{
			if (!bHas)
			{
				return false;
			}
			Node->RemoveField(Field);
			return true;
		}

		// The rounded comparison, as in SetNodePosition: 240.5 and 241 are the same size to an editor
		// that can only express ints, and rewriting the fraction away is a change nobody asked for.
		if (bHas && FMath::RoundToInt(Stored) == Value)
		{
			return false;
		}

		Node->SetNumberField(Field, static_cast<double>(Value));
		return true;
	};

	// Both, then decide -- not `A || B`, which would skip the second axis whenever the first changed.
	const bool bWidthChanged = WriteAxis(TEXT("width"), Width);
	const bool bHeightChanged = WriteAxis(TEXT("height"), Height);
	if (!bWidthChanged && !bHeightChanged)
	{
		return false;
	}

	Doc.MarkDirty();
	return true;
}

bool JsonValuesEqual(const TSharedPtr<FJsonValue>& A, const TSharedPtr<FJsonValue>& B)
{
	if (!A.IsValid() || !B.IsValid())
	{
		// Two absent values are equal; one absent value is not equal to any present one, including
		// a present JSON null -- "the key is not there" and "the key holds null" are different facts.
		return A.IsValid() == B.IsValid();
	}
	if (A->Type != B->Type)
	{
		return false;
	}

	switch (A->Type)
	{
	case EJson::Null:
		return true;
	case EJson::Boolean:
		return A->AsBool() == B->AsBool();
	case EJson::Number:
		// Exact, not near: this decides whether a value is written back, and a tolerance would let a
		// writer that loses precision look like a no-op. Same reasoning as the JSON differ's Object.is.
		return A->AsNumber() == B->AsNumber();
	case EJson::String:
		// Case-sensitive, matching the web: "Auto" and "auto" are different option values.
		return A->AsString().Equals(B->AsString(), ESearchCase::CaseSensitive);
	case EJson::Array:
	{
		const TArray<TSharedPtr<FJsonValue>>& ArrayA = A->AsArray();
		const TArray<TSharedPtr<FJsonValue>>& ArrayB = B->AsArray();
		if (ArrayA.Num() != ArrayB.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < ArrayA.Num(); ++Index)
		{
			if (!JsonValuesEqual(ArrayA[Index], ArrayB[Index]))
			{
				return false;
			}
		}
		return true;
	}
	case EJson::Object:
	{
		const TSharedPtr<FJsonObject> ObjectA = A->AsObject();
		const TSharedPtr<FJsonObject> ObjectB = B->AsObject();
		if (!ObjectA.IsValid() || !ObjectB.IsValid())
		{
			return ObjectA.IsValid() == ObjectB.IsValid();
		}
		if (ObjectA->Values.Num() != ObjectB->Values.Num())
		{
			return false;
		}
		// `auto`, not TPair<FString, ...>: FJsonObject::Values is keyed by UE::FSharedString, and naming
		// FString here compiles as a per-element conversion whose result cannot be fed back to Find.
		for (const auto& Pair : ObjectA->Values)
		{
			const TSharedPtr<FJsonValue>* Other = ObjectB->Values.Find(Pair.Key);
			if (!Other || !JsonValuesEqual(Pair.Value, *Other))
			{
				return false;
			}
		}
		return true;
	}
	default:
		return false;
	}
}

bool SetNodeName(FUnrealCanvasBoardDoc& Doc, const FString& NodeId, const FString& Name)
{
	if (!Doc.IsLoaded() || NodeId.IsEmpty())
	{
		return false;
	}

	const TSharedPtr<FJsonObject> Node = Doc.FindNodeById(NodeId);
	if (!Node.IsValid())
	{
		return false;
	}

	FString Stored;
	const bool bHasName = Node->TryGetStringField(TEXT("name"), Stored);

	if (Name.IsEmpty())
	{
		// See the header: an absent `name` and an empty one are different facts, and undo makes the
		// difference reachable. Removing the key is what lets a node that never had a name come back
		// from a rename byte-identical.
		if (!bHasName)
		{
			return false;
		}
		Node->RemoveField(TEXT("name"));
		Doc.MarkDirty();
		return true;
	}

	if (bHasName && Stored.Equals(Name, ESearchCase::CaseSensitive))
	{
		return false;
	}

	Node->SetStringField(TEXT("name"), Name);
	Doc.MarkDirty();
	return true;
}

bool SetNodeParam(FUnrealCanvasBoardDoc& Doc, const FString& NodeId, const FString& Key, const TSharedPtr<FJsonValue>& Value)
{
	if (!Doc.IsLoaded() || NodeId.IsEmpty() || Key.IsEmpty())
	{
		return false;
	}

	const TSharedPtr<FJsonObject> Node = Doc.FindNodeById(NodeId);
	if (!Node.IsValid())
	{
		return false;
	}

	TSharedPtr<FJsonObject> Params;
	const TSharedPtr<FJsonObject>* Existing = nullptr;
	if (Node->TryGetObjectField(TEXT("params"), Existing) && Existing)
	{
		Params = *Existing;
	}

	const TSharedPtr<FJsonValue> Stored = Params.IsValid() ? Params->TryGetField(Key) : nullptr;
	if (JsonValuesEqual(Stored, Value))
	{
		return false;
	}

	if (!Value.IsValid())
	{
		// Clearing a key on a node that has no params object at all is already the requested state; the
		// equality test above caught it, so reaching here means Params exists.
		Params->RemoveField(Key);
		Doc.MarkDirty();
		return true;
	}

	if (!Params.IsValid())
	{
		Params = MakeShared<FJsonObject>();
		Node->SetObjectField(TEXT("params"), Params);
	}
	Params->SetField(Key, Value);
	Doc.MarkDirty();
	return true;
}

bool ReplaceNodeParams(FUnrealCanvasBoardDoc& Doc, const FString& NodeId, const TSharedPtr<FJsonObject>& Params)
{
	if (!Doc.IsLoaded() || NodeId.IsEmpty())
	{
		return false;
	}

	const TSharedPtr<FJsonObject> Node = Doc.FindNodeById(NodeId);
	if (!Node.IsValid())
	{
		return false;
	}

	const TSharedPtr<FJsonValue> Current = Node->TryGetField(TEXT("params"));
	TSharedPtr<FJsonValue> Replacement;
	if (Params.IsValid())
	{
		Replacement = MakeShared<FJsonValueObject>(Params);
	}
	if (JsonValuesEqual(Current, Replacement))
	{
		return false;
	}

	if (Params.IsValid())
	{
		Node->SetObjectField(TEXT("params"), Params);
	}
	else
	{
		Node->RemoveField(TEXT("params"));
	}
	Doc.MarkDirty();
	return true;
}

FString SerializeNodeParams(const TSharedPtr<FJsonObject>& NodeJson)
{
	if (!NodeJson.IsValid())
	{
		return FString();
	}

	const TSharedPtr<FJsonObject>* Params = nullptr;
	if (!NodeJson->TryGetObjectField(TEXT("params"), Params) || !Params || !Params->IsValid())
	{
		return FString();
	}

	FString Out;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
	FJsonSerializer::Serialize(Params->ToSharedRef(), Writer);
	return Out;
}

TSharedPtr<FJsonObject> ParseParams(const FString& Json)
{
	if (Json.IsEmpty())
	{
		return nullptr;
	}

	TSharedPtr<FJsonObject> Parsed;
	const TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Parsed))
	{
		return nullptr;
	}
	return Parsed;
}

namespace
{
	/** The document's `edges` array, or null when it has none. */
	const TArray<TSharedPtr<FJsonValue>>* FindEdges(const FUnrealCanvasBoardDoc& Doc)
	{
		if (!Doc.IsLoaded())
		{
			return nullptr;
		}
		const TArray<TSharedPtr<FJsonValue>>* Edges = nullptr;
		if (!Doc.GetRoot()->TryGetArrayField(TEXT("edges"), Edges))
		{
			return nullptr;
		}
		return Edges;
	}

	/** `UnrealCanvasJson::ReadString`, not `GetStringField`: the engine one logs a warning per absent field,
	 *  and these scans ask every edge on the canvas about fields a malformed one may not have. */
	bool FieldIs(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, const FString& Value)
	{
		return UnrealCanvasJson::ReadString(Obj, Field).Equals(Value, ESearchCase::CaseSensitive);
	}

	/** True when this edge lands on the given input pin. */
	bool EdgeTargets(const TSharedPtr<FJsonObject>& Edge, const FString& NodeId, const FString& PinId)
	{
		return Edge.IsValid() && FieldIs(Edge, TEXT("targetNodeId"), NodeId) && FieldIs(Edge, TEXT("targetPinId"), PinId);
	}

	/**
	 * An edge id in the shape the web writes.
	 *
	 * The web mints these with `uuidv4()`, so lowercase digits-with-hyphens is the format that makes a
	 * Slate-authored edge indistinguishable from a web-authored one in the file. Nothing parses an edge
	 * id -- it is an opaque key -- but a document where you can tell which editor drew each wire is one
	 * where somebody eventually writes code that cares. Deferred to UnrealCanvasNodeMint rather than restated,
	 * because a *second* opinion about the format is exactly how one of them would end up wrong.
	 */
	FString NewEdgeId()
	{
		return UnrealCanvasNodeMint::NewId();
	}
}

bool SetPinEdges(
	FUnrealCanvasBoardDoc& Doc,
	const FString& TargetNodeId,
	const FString& TargetPinId,
	const TArray<FUnrealCanvasEdgeEnd>& Sources)
{
	if (!Doc.IsLoaded() || TargetNodeId.IsEmpty() || TargetPinId.IsEmpty())
	{
		return false;
	}

	TArray<TSharedPtr<FJsonValue>> Edges;
	if (const TArray<TSharedPtr<FJsonValue>>* Existing = FindEdges(Doc))
	{
		Edges = *Existing;
	}

	// Split into "lands on this pin" and everything else, keeping the rest in document order. The
	// survivors are then matched against the desired sources, so an edge that is still wanted keeps its
	// own object -- id, waypoints and any field this editor does not model included.
	TArray<TSharedPtr<FJsonObject>> Incoming;
	TArray<TSharedPtr<FJsonValue>> Others;
	for (const TSharedPtr<FJsonValue>& Value : Edges)
	{
		const TSharedPtr<FJsonObject> Edge = Value.IsValid() ? Value->AsObject() : nullptr;
		if (EdgeTargets(Edge, TargetNodeId, TargetPinId))
		{
			Incoming.Add(Edge);
		}
		else
		{
			Others.Add(Value);
		}
	}

	TArray<TSharedPtr<FJsonValue>> Kept;
	Kept.Reserve(Sources.Num());
	bool bChanged = false;

	for (const FUnrealCanvasEdgeEnd& Source : Sources)
	{
		const int32 Match = Incoming.IndexOfByPredicate(
			[&Source](const TSharedPtr<FJsonObject>& Edge)
			{
				return FieldIs(Edge, TEXT("sourceNodeId"), Source.NodeId)
					&& FieldIs(Edge, TEXT("sourcePinId"), Source.PinId);
			});

		if (Match != INDEX_NONE)
		{
			Kept.Add(MakeShared<FJsonValueObject>(Incoming[Match]));
			Incoming.RemoveAt(Match);
			continue;
		}

		const TSharedPtr<FJsonObject> Edge = MakeShared<FJsonObject>();
		Edge->SetStringField(TEXT("id"), NewEdgeId());
		Edge->SetStringField(TEXT("sourceNodeId"), Source.NodeId);
		Edge->SetStringField(TEXT("sourcePinId"), Source.PinId);
		Edge->SetStringField(TEXT("targetNodeId"), TargetNodeId);
		Edge->SetStringField(TEXT("targetPinId"), TargetPinId);
		Kept.Add(MakeShared<FJsonValueObject>(Edge));
		bChanged = true;
	}

	// Anything left in Incoming was not asked for, so it is being removed. Two very different things
	// land here, and only one of them is a user gesture.
	//
	// A leftover whose source pin is NOT among the desired sources is a wire somebody deleted -- normal,
	// and saying so on every disconnect would be noise. A leftover whose source pin IS among them is a
	// *duplicate*: two edge objects with the same four endpoints, which the graph cannot represent
	// because a link there is a pair of pins, not an object with an id. Reconciling the document to the
	// graph therefore removes it, and nothing the user did was aimed at it. 8 of 339 corpus canvases
	// carry exactly one such pair, all web-authored, so this is a real condition rather than a
	// hypothetical -- and dropping an edge object with its id and any unmodelled fields is a thing this
	// editor should be caught saying out loud rather than something a later diff has to discover.
	for (const TSharedPtr<FJsonObject>& Leftover : Incoming)
	{
		const bool bDuplicate = Sources.ContainsByPredicate(
			[&Leftover](const FUnrealCanvasEdgeEnd& Source)
			{
				return FieldIs(Leftover, TEXT("sourceNodeId"), Source.NodeId)
					&& FieldIs(Leftover, TEXT("sourcePinId"), Source.PinId);
			});
		if (bDuplicate)
		{
			FString EdgeId;
			if (Leftover.IsValid())
			{
				Leftover->TryGetStringField(TEXT("id"), EdgeId);
			}
			UE_LOGF(
				LogUnrealCanvasClient,
				Warning,
				"Dropping redundant edge %ls: the document holds it twice on %ls.%ls, and the graph "
				"carries one link per pin pair. The wire itself survives.",
				*EdgeId,
				*TargetNodeId,
				*TargetPinId);
		}
	}

	bChanged = bChanged || Incoming.Num() > 0;
	if (!bChanged)
	{
		return false;
	}

	// Kept goes at the END rather than back where the old edges sat. That is what the web does -- edges
	// are appended as they are drawn -- and reconstructing original positions would mean tracking an
	// index per surviving edge to preserve an order nothing reads.
	Others.Append(MoveTemp(Kept));
	Doc.GetRootMutable()->SetArrayField(TEXT("edges"), Others);
	Doc.MarkDirty();
	return true;
}

FString SerializeEdges(const FUnrealCanvasBoardDoc& Doc)
{
	const TArray<TSharedPtr<FJsonValue>>* Edges = FindEdges(Doc);
	if (!Edges || Edges->Num() == 0)
	{
		return FString();
	}

	FString Out;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
	FJsonSerializer::Serialize(*Edges, Writer);
	return Out;
}

bool ReplaceEdges(FUnrealCanvasBoardDoc& Doc, const FString& Json)
{
	if (!Doc.IsLoaded())
	{
		return false;
	}

	TArray<TSharedPtr<FJsonValue>> Parsed;
	if (!Json.IsEmpty())
	{
		const TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(Json);
		if (!FJsonSerializer::Deserialize(Reader, Parsed))
		{
			// A tape this editor wrote and cannot read back is a bug, and applying half of it would leave
			// the document in a state no gesture produced. Refuse instead.
			return false;
		}
	}

	const TSharedPtr<FJsonValue> Current = Doc.GetRoot()->TryGetField(TEXT("edges"));

	// An emptied tape restores an EMPTY array when the document already had the key, rather than
	// removing it: every canvas the web writes carries `edges`, and a document that lost the key
	// because its last wire was undone would differ from one that never had a wire -- a round-trip
	// diff for an edit the user reversed. Only a document that genuinely had no `edges` gets none.
	const bool bWriteArray = Parsed.Num() > 0 || (Current.IsValid() && Current->Type == EJson::Array);

	// Compared against what is about to be WRITTEN, not against the tape. Those differ in exactly one
	// case -- an empty tape over a document that already holds an empty array -- and getting it wrong
	// there means every undo on an unwired canvas reports a change and costs a PUT.
	const TSharedPtr<FJsonValue> Replacement =
		bWriteArray ? MakeShared<FJsonValueArray>(Parsed) : TSharedPtr<FJsonValue>();
	if (JsonValuesEqual(Current, Replacement))
	{
		return false;
	}

	if (bWriteArray)
	{
		Doc.GetRootMutable()->SetArrayField(TEXT("edges"), Parsed);
	}
	else
	{
		Doc.GetRootMutable()->RemoveField(TEXT("edges"));
	}
	Doc.MarkDirty();
	return true;
}

bool RemoveNode(FUnrealCanvasBoardDoc& Doc, const FString& NodeId, int32& OutIndex)
{
	OutIndex = INDEX_NONE;
	if (!Doc.IsLoaded() || NodeId.IsEmpty())
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
	if (!Doc.GetRoot()->TryGetArrayField(TEXT("nodes"), Nodes) || !Nodes)
	{
		return false;
	}

	TArray<TSharedPtr<FJsonValue>> Remaining;
	Remaining.Reserve(Nodes->Num());
	for (const TSharedPtr<FJsonValue>& Value : *Nodes)
	{
		const TSharedPtr<FJsonObject> Node = Value.IsValid() ? Value->AsObject() : nullptr;
		if (Node.IsValid() && FieldIs(Node, TEXT("id"), NodeId))
		{
			OutIndex = Remaining.Num();
			continue;
		}
		Remaining.Add(Value);
	}

	if (OutIndex == INDEX_NONE)
	{
		return false;
	}

	Doc.GetRootMutable()->SetArrayField(TEXT("nodes"), Remaining);

	// Both ends, not just the incoming ones. An edge whose SOURCE is gone is exactly the dangling edge
	// FUnrealCanvasRunPlan reports as "a wire leads to a node that is not on this canvas" -- a warning that
	// exists for documents damaged elsewhere, not a state this editor should be creating.
	if (const TArray<TSharedPtr<FJsonValue>>* Edges = FindEdges(Doc))
	{
		TArray<TSharedPtr<FJsonValue>> Survivors;
		Survivors.Reserve(Edges->Num());
		for (const TSharedPtr<FJsonValue>& Value : *Edges)
		{
			const TSharedPtr<FJsonObject> Edge = Value.IsValid() ? Value->AsObject() : nullptr;
			if (Edge.IsValid()
				&& (FieldIs(Edge, TEXT("sourceNodeId"), NodeId) || FieldIs(Edge, TEXT("targetNodeId"), NodeId)))
			{
				continue;
			}
			Survivors.Add(Value);
		}
		if (Survivors.Num() != Edges->Num())
		{
			Doc.GetRootMutable()->SetArrayField(TEXT("edges"), Survivors);
		}
	}

	Doc.MarkDirty();
	return true;
}

bool InsertNode(FUnrealCanvasBoardDoc& Doc, const TSharedPtr<FJsonObject>& NodeJson, int32 Index)
{
	if (!Doc.IsLoaded() || !NodeJson.IsValid())
	{
		return false;
	}

	const FString NodeId = UnrealCanvasJson::ReadString(NodeJson, TEXT("id"));
	if (NodeId.IsEmpty() || Doc.FindNodeById(NodeId).IsValid())
	{
		return false;
	}

	TArray<TSharedPtr<FJsonValue>> Nodes;
	const TArray<TSharedPtr<FJsonValue>>* Existing = nullptr;
	if (Doc.GetRoot()->TryGetArrayField(TEXT("nodes"), Existing) && Existing)
	{
		Nodes = *Existing;
	}

	// Clamped rather than refused: the index came from a delete that may have been followed by other
	// edits, and putting the node back at the end is a better answer than not putting it back.
	Nodes.Insert(MakeShared<FJsonValueObject>(NodeJson), FMath::Clamp(Index, 0, Nodes.Num()));
	Doc.GetRootMutable()->SetArrayField(TEXT("nodes"), Nodes);
	Doc.MarkDirty();
	return true;
}

void AppendPin(const TSharedPtr<FJsonObject>& NodeJson, const TSharedPtr<FJsonObject>& PinJson)
{
	if (!NodeJson.IsValid() || !PinJson.IsValid())
	{
		return;
	}

	TArray<TSharedPtr<FJsonValue>> Pins;
	const TArray<TSharedPtr<FJsonValue>>* Existing = nullptr;
	if (NodeJson->TryGetArrayField(TEXT("pins"), Existing) && Existing)
	{
		Pins = *Existing;
	}
	Pins.Add(MakeShared<FJsonValueObject>(PinJson));
	NodeJson->SetArrayField(TEXT("pins"), Pins);
}

bool AppendNodePin(FUnrealCanvasBoardDoc& Doc, const FString& NodeId, const TSharedPtr<FJsonObject>& PinJson)
{
	if (!Doc.IsLoaded() || NodeId.IsEmpty() || !PinJson.IsValid())
	{
		return false;
	}

	const TSharedPtr<FJsonObject> Node = Doc.FindNodeById(NodeId);
	if (!Node.IsValid())
	{
		return false;
	}

	AppendPin(Node, PinJson);
	Doc.MarkDirty();
	return true;
}

bool RemoveNodePin(FUnrealCanvasBoardDoc& Doc, const FString& NodeId, const FString& PinId)
{
	if (!Doc.IsLoaded() || NodeId.IsEmpty() || PinId.IsEmpty())
	{
		return false;
	}

	const TSharedPtr<FJsonObject> Node = Doc.FindNodeById(NodeId);
	if (!Node.IsValid())
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* Existing = nullptr;
	if (!Node->TryGetArrayField(TEXT("pins"), Existing) || !Existing)
	{
		return false;
	}

	TArray<TSharedPtr<FJsonValue>> Pins = *Existing;
	const int32 Removed = Pins.RemoveAll(
		[&PinId](const TSharedPtr<FJsonValue>& Value)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			return Value.IsValid() && Value->TryGetObject(Object) && Object
				&& UnrealCanvasJson::ReadString(*Object, TEXT("id")) == PinId;
		});

	if (Removed == 0)
	{
		return false;
	}

	// The array stays, empty, rather than being removed with its last pin. A node with `pins: []` and a
	// node with no `pins` key are the same fact to both UIs, and leaving the key alone keeps the edit to
	// the smallest set of values that expresses it -- which is the round-trip contract this file exists
	// to keep.
	Node->SetArrayField(TEXT("pins"), Pins);
	Doc.MarkDirty();
	return true;
}

FString SerializeNodePins(const TSharedPtr<FJsonObject>& NodeJson)
{
	if (!NodeJson.IsValid())
	{
		return FString();
	}

	const TArray<TSharedPtr<FJsonValue>>* Pins = nullptr;
	if (!NodeJson->TryGetArrayField(TEXT("pins"), Pins) || !Pins)
	{
		return FString();
	}

	// Wrapped in an object because FJsonSerializer's array overload takes a value array and the reader
	// side has no matching "parse a bare array" that tolerates an empty string -- and a node with an
	// empty `pins` array is a different fact from a node with none, which the wrapper preserves.
	const TSharedPtr<FJsonObject> Wrapper = MakeShared<FJsonObject>();
	Wrapper->SetArrayField(TEXT("pins"), *Pins);

	FString Out;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
	FJsonSerializer::Serialize(Wrapper.ToSharedRef(), Writer);
	return Out;
}

bool ReplaceNodePins(FUnrealCanvasBoardDoc& Doc, const FString& NodeId, const FString& Json)
{
	if (!Doc.IsLoaded() || NodeId.IsEmpty())
	{
		return false;
	}

	const TSharedPtr<FJsonObject> Node = Doc.FindNodeById(NodeId);
	if (!Node.IsValid())
	{
		return false;
	}

	const TSharedPtr<FJsonObject> Parsed = ParseParams(Json);
	const TSharedPtr<FJsonValue> Replacement = Parsed.IsValid() ? Parsed->TryGetField(TEXT("pins")) : nullptr;
	const TSharedPtr<FJsonValue> Current = Node->TryGetField(TEXT("pins"));
	if (JsonValuesEqual(Current, Replacement))
	{
		return false;
	}

	if (Replacement.IsValid())
	{
		Node->SetField(TEXT("pins"), Replacement);
	}
	else
	{
		Node->RemoveField(TEXT("pins"));
	}
	Doc.MarkDirty();
	return true;
}

} // namespace UnrealCanvasBoardEdits
