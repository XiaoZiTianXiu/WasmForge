// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasGraphEdges.h"

#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasJsonRead.h"

namespace UnrealCanvasGraphEdges
{
	TMap<FString, FUnrealCanvasEdgeEnd> IncomingByPinId(const FUnrealCanvasBoardDoc& Doc, const FString& NodeId)
	{
		TMap<FString, FUnrealCanvasEdgeEnd> Incoming;

		const TArray<TSharedPtr<FJsonValue>>* Edges = nullptr;
		if (!Doc.GetRoot().IsValid() || !Doc.GetRoot()->TryGetArrayField(TEXT("edges"), Edges) || !Edges)
		{
			return Incoming;
		}

		for (const TSharedPtr<FJsonValue>& Value : *Edges)
		{
			const TSharedPtr<FJsonObject>* Edge = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Edge) || !Edge)
			{
				continue;
			}
			if (UnrealCanvasJson::ReadString(*Edge, TEXT("targetNodeId")) != NodeId)
			{
				continue;
			}

			Incoming.Add(
				UnrealCanvasJson::ReadString(*Edge, TEXT("targetPinId")),
				FUnrealCanvasEdgeEnd{
					UnrealCanvasJson::ReadString(*Edge, TEXT("sourceNodeId")),
					UnrealCanvasJson::ReadString(*Edge, TEXT("sourcePinId")) });
		}

		return Incoming;
	}

	TArray<FString> UpstreamNodeIds(const FUnrealCanvasBoardDoc& Doc, const FString& NodeId)
	{
		TArray<FString> Ids;

		const TArray<TSharedPtr<FJsonValue>>* Edges = nullptr;
		if (!Doc.GetRoot().IsValid() || !Doc.GetRoot()->TryGetArrayField(TEXT("edges"), Edges) || !Edges)
		{
			return Ids;
		}

		// Document-edge order rather than the map's, because the map is keyed by pin id and iterating
		// it would hand the planner a different order on a rebuild of the same canvas. Nothing depends
		// on that order being meaningful -- but a plan that reorders itself between two runs of the
		// same graph is a plan whose gate cannot assert anything.
		for (const TSharedPtr<FJsonValue>& Value : *Edges)
		{
			const TSharedPtr<FJsonObject>* Edge = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Edge) || !Edge)
			{
				continue;
			}
			if (UnrealCanvasJson::ReadString(*Edge, TEXT("targetNodeId")) != NodeId)
			{
				continue;
			}

			const FString SourceId = UnrealCanvasJson::ReadString(*Edge, TEXT("sourceNodeId"));

			// A self-edge is not a dependency, it is a document that would deadlock its own planner.
			// Dropped here rather than reported, because the cycle check downstream is about real
			// cycles and this one carries no information.
			if (SourceId.IsEmpty() || SourceId == NodeId)
			{
				continue;
			}

			Ids.AddUnique(SourceId);
		}

		return Ids;
	}

	TArray<FUnrealCanvasEdgeEnd> OutgoingFromPin(
		const FUnrealCanvasBoardDoc& Doc, const FString& NodeId, const FString& PinId)
	{
		TArray<FUnrealCanvasEdgeEnd> Targets;

		const TArray<TSharedPtr<FJsonValue>>* Edges = nullptr;
		if (!Doc.GetRoot().IsValid() || !Doc.GetRoot()->TryGetArrayField(TEXT("edges"), Edges) || !Edges)
		{
			return Targets;
		}

		for (const TSharedPtr<FJsonValue>& Value : *Edges)
		{
			const TSharedPtr<FJsonObject>* Edge = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Edge) || !Edge)
			{
				continue;
			}
			if (UnrealCanvasJson::ReadString(*Edge, TEXT("sourceNodeId")) != NodeId)
			{
				continue;
			}

			// Pin-scoped, not node-scoped. A multi-output node's pins are independent value sources, and
			// merging them would let one pin's target decide another pin's control.
			if (UnrealCanvasJson::ReadString(*Edge, TEXT("sourcePinId")) != PinId)
			{
				continue;
			}

			Targets.Add(
				FUnrealCanvasEdgeEnd{
					UnrealCanvasJson::ReadString(*Edge, TEXT("targetNodeId")),
					UnrealCanvasJson::ReadString(*Edge, TEXT("targetPinId")) });
		}

		return Targets;
	}
}
