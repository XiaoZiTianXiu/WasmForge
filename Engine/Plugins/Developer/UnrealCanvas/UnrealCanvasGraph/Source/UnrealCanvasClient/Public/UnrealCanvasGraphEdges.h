// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FUnrealCanvasBoardDoc;

/** One end of an edge: a node and the pin on it. Which end depends on the query -- the source for
 *  IncomingByPinId, the target for OutgoingFromPin. */
struct FUnrealCanvasEdgeEnd
{
	FString NodeId;
	FString PinId;
};

/**
 * Reading the document's wiring.
 *
 * `edges[]` lives at the document root -- not on the nodes -- so answering "what feeds this node"
 * means a scan of every edge on the canvas, and two separate features now need that answer:
 * FUnrealCanvasRunRequest, to find the file an input pin should carry, and FUnrealCanvasRunPlan, to find which
 * upstream nodes have to run first. Those are different questions about the same three lines of
 * traversal, and the second one is exactly where a private copy would have been made.
 *
 * Deliberately not a graph object. There is no adjacency index to build and invalidate here: a
 * canvas is a few dozen edges, both callers ask about one node at a time, and a cache that can go
 * stale against a document the user is editing would cost more than the scan it saves.
 */
namespace UnrealCanvasGraphEdges
{
	/**
	 * This node's incoming edges, keyed by the id of the pin they land on.
	 *
	 * Last edge wins on a duplicated target pin. Unreal Canvas's own editors do not produce that, and
	 * picking one beats reporting the same input twice.
	 */
	UNREALCANVASCLIENT_API TMap<FString, FUnrealCanvasEdgeEnd> IncomingByPinId(const FUnrealCanvasBoardDoc& Doc, const FString& NodeId);

	/**
	 * The distinct nodes feeding this one, in document-edge order.
	 *
	 * Distinct because a node wired into three reference-image pins is still one upstream dependency,
	 * and a planner that counted it three times would wait for it three times.
	 */
	UNREALCANVASCLIENT_API TArray<FString> UpstreamNodeIds(const FUnrealCanvasBoardDoc& Doc, const FString& NodeId);

	/**
	 * Everything ONE output pin feeds, in document-edge order.
	 *
	 * The mirror of IncomingByPinId, and it exists for a question the incoming direction cannot answer:
	 * what a value SOURCE should look like. A `constant` node has no schema of its own, so the control
	 * its output pin deserves -- a model picker, an aspect-ratio dropdown, a text box -- is a property
	 * of the pins it feeds. See UnrealCanvasPinControlSpec.
	 *
	 * Returned as an array rather than a map, and NOT deduplicated by node: one source pin legitimately
	 * fans out to several targets, and each target is a separate vote on what the control should be.
	 * Collapsing them would silently drop the disagreement that has to be reported.
	 *
	 * Self-edges are kept here, unlike UpstreamNodeIds. That function drops them because a node cannot
	 * be its own dependency; this one is describing wiring, and a document with a self-edge should show
	 * it rather than have it quietly disappear.
	 */
	UNREALCANVASCLIENT_API TArray<FUnrealCanvasEdgeEnd> OutgoingFromPin(
		const FUnrealCanvasBoardDoc& Doc, const FString& NodeId, const FString& PinId);
}
