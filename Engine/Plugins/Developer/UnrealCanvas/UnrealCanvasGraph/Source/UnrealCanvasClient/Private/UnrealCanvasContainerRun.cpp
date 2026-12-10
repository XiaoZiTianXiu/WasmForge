// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasContainerRun.h"

#include "Dom/JsonValue.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasChildCanvas.h"
#include "UnrealCanvasContainerDisplay.h"
#include "UnrealCanvasGraphEdges.h"
#include "UnrealCanvasJsonRead.h"
#include "UnrealCanvasNodeKindManifest.h"
#include "UnrealCanvasNodeRunState.h"
#include "UnrealCanvasResultCache.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasContainerRun"

namespace
{
	/** Every node object on a canvas, skipping malformed entries. */
	TArray<TSharedPtr<FJsonObject>> ReadNodes(const FUnrealCanvasBoardDoc& Doc)
	{
		TArray<TSharedPtr<FJsonObject>> Nodes;

		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Doc.IsLoaded() || !Doc.GetRoot()->TryGetArrayField(TEXT("nodes"), Values) || !Values)
		{
			return Nodes;
		}

		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			const TSharedPtr<FJsonObject>* Node = nullptr;
			if (Value.IsValid() && Value->TryGetObject(Node) && Node)
			{
				Nodes.Add(*Node);
			}
		}
		return Nodes;
	}

	/** A node's pins in one direction, in document order. */
	TArray<TSharedPtr<FJsonObject>> ReadPins(const TSharedPtr<FJsonObject>& NodeJson, const TCHAR* Direction)
	{
		TArray<TSharedPtr<FJsonObject>> Out;

		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!NodeJson.IsValid() || !NodeJson->TryGetArrayField(TEXT("pins"), Values) || !Values)
		{
			return Out;
		}

		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			const TSharedPtr<FJsonObject>* Pin = nullptr;
			if (Value.IsValid() && Value->TryGetObject(Pin) && Pin
				&& UnrealCanvasJson::ReadString(*Pin, TEXT("direction")) == Direction)
			{
				Out.Add(*Pin);
			}
		}
		return Out;
	}

	/**
	 * Can this editor run this node at all?
	 *
	 * The manifest's `serviceCategory` test, plus containers -- which is the same widening
	 * FUnrealCanvasRunPlan makes, and for the same reason: a container has no service category because it
	 * is not dispatched to one, and treating that as "cannot run" is what left subgraphs inert.
	 */
	bool IsRunnableNode(const TSharedPtr<FJsonObject>& NodeJson, const FUnrealCanvasNodeKindManifest& Manifest)
	{
		if (UnrealCanvasContainerRun::IsContainer(NodeJson))
		{
			return true;
		}

		const FUnrealCanvasNodeKind* KindDef = Manifest.FindKind(FName(*UnrealCanvasJson::ReadString(NodeJson, TEXT("kind"))));
		return KindDef != nullptr && !KindDef->ServiceCategory.IsNone();
	}

	double ReadPosition(const TSharedPtr<FJsonObject>& NodeJson, const TCHAR* Axis)
	{
		const TSharedPtr<FJsonObject>* Position = nullptr;
		if (!NodeJson.IsValid() || !NodeJson->TryGetObjectField(TEXT("position"), Position) || !Position)
		{
			return 0.0;
		}
		return UnrealCanvasJson::ReadNumber(*Position, Axis).Get(0.0);
	}
}

bool UnrealCanvasContainerRun::IsContainer(const TSharedPtr<FJsonObject>& NodeJson)
{
	return !UnrealCanvasChildCanvas::ResolveLiveId(NodeJson).IsEmpty();
}

bool UnrealCanvasContainerRun::HasRecordedOutputs(const TSharedPtr<FJsonObject>& NodeJson)
{
	for (const TSharedPtr<FJsonObject>& Version : UnrealCanvasJson::ReadObjectArray(NodeJson, TEXT("versions")))
	{
		if (UnrealCanvasJson::ReadString(Version, TEXT("type")) != TEXT("snapshot"))
		{
			continue;
		}

		const TSharedPtr<FJsonObject>* Metadata = nullptr;
		if (!Version->TryGetObjectField(TEXT("metadata"), Metadata) || !Metadata)
		{
			continue;
		}

		const TSharedPtr<FJsonObject>* OutputValues = nullptr;
		if ((*Metadata)->TryGetObjectField(TEXT("_outputValues"), OutputValues) && OutputValues
			&& (*OutputValues)->Values.Num() > 0)
		{
			return true;
		}
	}
	return false;
}

FUnrealCanvasExternalInputs UnrealCanvasContainerRun::ResolveExternalInputs(
	const FUnrealCanvasBoardDoc& ParentDoc,
	const FString& ParentCanvasId,
	const FString& ParentNodeId,
	const FUnrealCanvasResultCache& Cache)
{
	FUnrealCanvasExternalInputs External;

	const TSharedPtr<FJsonObject> NodeJson = ParentDoc.FindNodeById(ParentNodeId);
	if (!NodeJson.IsValid())
	{
		return External;
	}

	const TMap<FString, FUnrealCanvasEdgeEnd> Incoming = UnrealCanvasGraphEdges::IncomingByPinId(ParentDoc, ParentNodeId);

	for (const TSharedPtr<FJsonObject>& Pin : ReadPins(NodeJson, TEXT("input")))
	{
		const FString PinId = UnrealCanvasJson::ReadString(Pin, TEXT("id"));
		const FUnrealCanvasEdgeEnd* Source = Incoming.Find(PinId);
		if (!Source)
		{
			continue;
		}

		FString Path;
		FString Text;
		FUnrealCanvasRunRequest::ResolveWireValue(
			ParentDoc, ParentCanvasId, Cache, FUnrealCanvasExternalInputs::None(),
			Source->NodeId, Source->PinId,
			FName(*UnrealCanvasJson::ReadString(Pin, TEXT("dataType"))),
			Path, Text);

		// Path first: a wire carrying a file carries a file, and the text fallback exists only for the
		// pins whose whole content is text. Both empty means the upstream has nothing of this pin's
		// family yet, and that is left OUT rather than mapped to "" -- an empty entry would satisfy
		// the child's lookup and dispatch a generation with a blank path.
		const FString Value = !Path.IsEmpty() ? Path : Text;
		if (!Value.IsEmpty())
		{
			External.ByPinId.Add(PinId, Value);
		}
	}

	return External;
}

TArray<FString> UnrealCanvasContainerRun::ResolveTargets(
	const FUnrealCanvasBoardDoc& ChildDoc,
	const FUnrealCanvasNodeKindManifest& Manifest)
{
	const TArray<TSharedPtr<FJsonObject>> Nodes = ReadNodes(ChildDoc);

	TArray<FString> Runnable;
	for (const TSharedPtr<FJsonObject>& NodeJson : Nodes)
	{
		if (IsRunnableNode(NodeJson, Manifest))
		{
			Runnable.Add(UnrealCanvasJson::ReadString(NodeJson, TEXT("id")));
		}
	}

	// Walked upstream rather than downstream because that is the direction the edge reader already
	// answers in, and the question is symmetric: a node feeding a runnable node HAS a runnable
	// consumer, which is exactly what disqualifies it from being a sink.
	TSet<FString> Consumed;
	for (const FString& NodeId : Runnable)
	{
		for (const FString& UpstreamId : UnrealCanvasGraphEdges::UpstreamNodeIds(ChildDoc, NodeId))
		{
			Consumed.Add(UpstreamId);
		}
	}

	TArray<FString> Targets;
	for (const FString& NodeId : Runnable)
	{
		if (!Consumed.Contains(NodeId))
		{
			Targets.Add(NodeId);
		}
	}

	// Every runnable node feeds another one: a cycle, or a canvas whose terminal node is wired back
	// into itself. Targeting all of them lets FUnrealCanvasRunPlan report the loop it can name, rather than
	// this returning "nothing to run" about a canvas that is visibly full of work.
	return Targets.Num() > 0 ? Targets : Runnable;
}

UnrealCanvasContainerRun::FContainerOutputs UnrealCanvasContainerRun::CollectOutputs(
	const TSharedPtr<FJsonObject>& ParentNodeJson,
	const FUnrealCanvasBoardDoc& ChildDoc,
	const FString& ChildCanvasId,
	const FUnrealCanvasResultCache& Cache)
{
	FContainerOutputs Outputs;
	Outputs.OutputValues = MakeShared<FJsonObject>();

	TArray<TSharedPtr<FJsonObject>> OutputNodes;
	for (const TSharedPtr<FJsonObject>& NodeJson : ReadNodes(ChildDoc))
	{
		// The module's single canvasOutput literal lives in UnrealCanvasContainerDisplay, and asking it here
		// rather than restating the string is what keeps that "one line to delete" true.
		if (UnrealCanvasJson::ReadString(NodeJson, TEXT("kind")) == UnrealCanvasContainerDisplay::OutputPortKind)
		{
			OutputNodes.Add(NodeJson);
		}
	}

	// x then y, matching the web. This is the document's only statement of which output comes first,
	// and the container's pin order was minted from it.
	OutputNodes.Sort([](const TSharedPtr<FJsonObject>& A, const TSharedPtr<FJsonObject>& B)
	{
		const double Ax = ReadPosition(A, TEXT("x"));
		const double Bx = ReadPosition(B, TEXT("x"));
		return Ax != Bx ? Ax < Bx : ReadPosition(A, TEXT("y")) < ReadPosition(B, TEXT("y"));
	});

	const TArray<TSharedPtr<FJsonObject>> ParentOutPins = ReadPins(ParentNodeJson, TEXT("output"));

	for (const TSharedPtr<FJsonObject>& OutputNode : OutputNodes)
	{
		const FString OutputNodeId = UnrealCanvasJson::ReadString(OutputNode, TEXT("id"));
		const TMap<FString, FUnrealCanvasEdgeEnd> Incoming = UnrealCanvasGraphEdges::IncomingByPinId(ChildDoc, OutputNodeId);

		for (const TSharedPtr<FJsonObject>& Pin : ReadPins(OutputNode, TEXT("input")))
		{
			++Outputs.NumOutputsSeen;

			const FString ChildPinId = UnrealCanvasJson::ReadString(Pin, TEXT("id"));
			const FString ChildPinName = UnrealCanvasJson::ReadString(Pin, TEXT("name"));

			// The key is the PARENT's pin name, because that is the name a wire out of the container will
			// look this value up by. Matched by id, falling back to the child pin's own name.
			//
			// The web's ladder has a third rung between those two -- match the parent pin by NAME -- and
			// it is deliberately not here, because it cannot change the answer: a parent pin that matches
			// by name yields that same name, which is what the fallback already returns. Corpus: 145 of
			// 148 child output pins match by id, 1 matches by name and lands on the identical key either
			// way, and 2 have no parent output pin at all and take the fallback.
			FString Key = ChildPinName;
			for (const TSharedPtr<FJsonObject>& ParentPin : ParentOutPins)
			{
				if (UnrealCanvasJson::ReadString(ParentPin, TEXT("id")) == ChildPinId)
				{
					Key = UnrealCanvasJson::ReadString(ParentPin, TEXT("name"));
					break;
				}
			}

			const FUnrealCanvasEdgeEnd* Source = Incoming.Find(ChildPinId);
			if (!Source)
			{
				// An output nobody wired anything into. Counted above so the caller can say "ran, but
				// this output is not connected", and skipped here rather than recorded empty.
				continue;
			}

			FString Path;
			FString Text;
			FUnrealCanvasRunRequest::ResolveWireValue(
				ChildDoc, ChildCanvasId, Cache, FUnrealCanvasExternalInputs::None(),
				Source->NodeId, Source->PinId,
				FName(*UnrealCanvasJson::ReadString(Pin, TEXT("dataType"))),
				Path, Text);

			const FString Value = !Path.IsEmpty() ? Path : Text;
			if (!Value.IsEmpty() && !Key.IsEmpty())
			{
				Outputs.OutputValues->SetStringField(Key, Value);
			}
		}
	}

	return Outputs;
}

bool UnrealCanvasContainerRun::WriteSnapshotVersion(
	FUnrealCanvasBoardDoc& ParentDoc,
	const FString& ParentNodeId,
	const FString& ChildCanvasId,
	const FContainerOutputs& Outputs,
	FText& OutError)
{
	const TSharedPtr<FJsonObject> Node = ParentDoc.FindNodeById(ParentNodeId);
	if (!Node.IsValid())
	{
		OutError = FText::Format(
			LOCTEXT("NodeGoneFmt", "Node {0} is no longer on this canvas, so its result has nowhere to go."),
			FText::FromString(ParentNodeId));
		return false;
	}

	if (ChildCanvasId.IsEmpty())
	{
		OutError = LOCTEXT("NoChild", "This node no longer points at a canvas.");
		return false;
	}

	const TSharedRef<FJsonObject> Metadata = MakeShared<FJsonObject>();
	Metadata->SetObjectField(TEXT("_outputValues"),
		Outputs.OutputValues.IsValid() ? Outputs.OutputValues : MakeShared<FJsonObject>());

	// Both of these, both holding the child id. `subgraphId` is what the web's own container walkers
	// read off a version and `_snapshotCanvasId` is what its result resolution reads; 48 corpus
	// snapshots carry both and none carries only one, so writing one would be a shape neither UI has
	// ever produced.
	Metadata->SetStringField(TEXT("subgraphId"), ChildCanvasId);
	Metadata->SetStringField(TEXT("_snapshotCanvasId"), ChildCanvasId);

	const TSharedRef<FJsonObject> Version = MakeShared<FJsonObject>();
	Version->SetStringField(TEXT("id"), ChildCanvasId);
	Version->SetStringField(TEXT("canvasId"), ChildCanvasId);
	Version->SetStringField(TEXT("type"), TEXT("snapshot"));
	Version->SetNumberField(TEXT("timestamp"), FUnrealCanvasNodeRunState::NowMs());
	Version->SetArrayField(TEXT("files"), TArray<TSharedPtr<FJsonValue>>());
	Version->SetObjectField(TEXT("metadata"), Metadata);

	TArray<TSharedPtr<FJsonValue>> Versions;
	const TArray<TSharedPtr<FJsonValue>>* Existing = nullptr;
	if (Node->TryGetArrayField(TEXT("versions"), Existing) && Existing)
	{
		Versions = *Existing;
	}

	// Refreshed rather than appended -- see the header. The match is on the canvas the version names,
	// not on its id, because a document written by the web may have minted the version id separately
	// even though the two agree in all 252 corpus snapshots.
	int32 Slot = INDEX_NONE;
	for (int32 Index = 0; Index < Versions.Num(); ++Index)
	{
		const TSharedPtr<FJsonObject>* Entry = nullptr;
		if (Versions[Index].IsValid() && Versions[Index]->TryGetObject(Entry) && Entry
			&& UnrealCanvasJson::ReadString(*Entry, TEXT("type")) == TEXT("snapshot")
			&& UnrealCanvasJson::ReadString(*Entry, TEXT("canvasId")) == ChildCanvasId)
		{
			Slot = Index;
			break;
		}
	}

	if (Slot == INDEX_NONE)
	{
		Versions.Add(MakeShared<FJsonValueObject>(Version));
		Slot = Versions.Num() - 1;
	}
	else
	{
		Versions[Slot] = MakeShared<FJsonValueObject>(Version);
	}

	Node->SetArrayField(TEXT("versions"), Versions);
	Node->SetNumberField(TEXT("activeVersionIndex"), Slot);

	// The same clearing FUnrealCanvasRunCoordinator::AppendResultVersion does, for the same reason: a node
	// whose document still says `error` stays red under a result it just produced.
	if (UnrealCanvasJson::ReadString(Node, TEXT("status")) != TEXT("idle"))
	{
		Node->SetStringField(TEXT("status"), TEXT("idle"));
	}
	Node->RemoveField(TEXT("errorMessage"));
	Node->RemoveField(TEXT("progress"));
	Node->RemoveField(TEXT("statusMessage"));

	ParentDoc.MarkDirty();
	return true;
}

#undef LOCTEXT_NAMESPACE
