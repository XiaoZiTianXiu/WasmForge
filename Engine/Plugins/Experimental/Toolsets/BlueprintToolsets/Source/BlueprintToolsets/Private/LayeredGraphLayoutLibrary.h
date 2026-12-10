// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Vendored copy of GraphDslLayoutLibrary.h from the GraphDsl plugin.
// Renamed to avoid symbol and reflection collisions when both
// copies link into one editor. Expected to be dropped for the original once
// that lands, so upstream differences are tracked deliberately.
//
// To change this file: wrap the edit in "// BEGIN DIV-<short-tag>" /
// "// END DIV-<short-tag>", say why on the BEGIN line, and check in. That is
// the whole obligation -- the divergence index is maintained outside the depot
// and can be caught up afterwards. An edit NOT inside such a block is what
// costs us the ability to re-sync, because it becomes indistinguishable from
// upstream's own code.
#pragma once

// BEGIN DIV-no-script-exposure - upstream reflects this library so the layout engine can be driven
// from script. We do not: the only reflected entry point is
// UEditorToolsetBlueprintLayoutLibrary::ArrangeGraphLayered, which builds every value below itself
// from a UEdGraph. Dropping USTRUCT/UCLASS/UFUNCTION here removes an entire class of
// unvalidated-caller-data defects at the source instead of validating each field against a caller
// that cannot exist, and it takes the generated header with it. Supersedes DIV-library-minimal-api.
#include "CoreMinimal.h"
#include "LayeredGraphLayout.h"

// The layered-layout node as the Blueprint adapter builds it.
struct FEditorToolsetLayoutNode
{
	int32 Cluster = 0;

	bool bBoxedCluster = false;

	// A pinned node keeps Position verbatim and acts as an obstacle.
	bool bPinned = false;

	FIntPoint Position = FIntPoint(0, 0);

	bool bLonely = false;

	// Deterministic document-derived footprint; never use live widget size.
	FIntPoint Size = FIntPoint(UE::EditorToolset::LayeredLayout::NodeWidth, UE::EditorToolset::LayeredLayout::NodeHeight);
};

struct FEditorToolsetLayoutEdge
{
	int32 Source = -1;

	int32 Dest = -1;

	// Barycenter weight; non-positive values layer without steering rows.
	int32 RowWeight = 1;

	// Pin Y offsets align connected pins instead of node origins.
	int32 SrcAnchorOffsetY = 0;

	int32 DstAnchorOffsetY = 0;
};

// Entry point to the shared layered layout, for callers inside this module.
class FEditorToolsetLayoutLibrary
{
public:
	// Result indices correspond to Nodes; pinned entries retain Position.
	static TArray<FIntPoint> RunLayeredLayout(
		const TArray<FEditorToolsetLayoutNode>& Nodes,
		const TArray<FEditorToolsetLayoutEdge>& Edges);

	// Nested variant: each cluster maps to its parent box or INDEX_NONE. Empty selects flat layout.
	static TArray<FIntPoint> RunLayeredLayoutNested(
		const TArray<FEditorToolsetLayoutNode>& Nodes,
		const TArray<FEditorToolsetLayoutEdge>& Edges,
		const TArray<int32>& ClusterParents);
};
// END DIV-no-script-exposure
