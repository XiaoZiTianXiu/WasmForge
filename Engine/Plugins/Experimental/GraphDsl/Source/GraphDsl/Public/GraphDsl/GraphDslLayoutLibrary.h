// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "GraphDsl/GraphDslLayeredLayout.h"
#include "GraphDslLayoutLibrary.generated.h"

// Script-facing layered-layout node. Reflected boolean names omit the C++ 'b' prefix.
USTRUCT(BlueprintType)
struct FGraphDslLayoutNode
{
	GENERATED_BODY()

	// Layout cluster containing this node.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GraphDsl")
	int32 Cluster = 0;

	// Treats the cluster as a rigid comment-box cell.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GraphDsl")
	bool bBoxedCluster = false;

	// A pinned node keeps Position verbatim and acts as an obstacle.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GraphDsl")
	bool bPinned = false;

	// Authored position used by pinned nodes and as initial data for other nodes.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GraphDsl")
	FIntPoint Position = FIntPoint(0, 0);

	// True when the node has no connections, including connections outside the layout input.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GraphDsl")
	bool bLonely = false;

	// Deterministic document-derived footprint; never use live widget size.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GraphDsl")
	FIntPoint Size = FIntPoint(UE::GraphDsl::LayeredLayout::NodeWidth, UE::GraphDsl::LayeredLayout::NodeHeight);
};

USTRUCT(BlueprintType)
struct FGraphDslLayoutEdge
{
	GENERATED_BODY()

	// Source node index.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GraphDsl")
	int32 Source = -1;

	// Destination node index.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GraphDsl")
	int32 Dest = -1;

	// Barycenter weight; non-positive values layer without steering rows.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GraphDsl")
	int32 RowWeight = 1;

	// Pin Y offsets align connected pins instead of node origins.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GraphDsl")
	int32 SrcAnchorOffsetY = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GraphDsl")
	int32 DstAnchorOffsetY = 0;
};

// Reflected entry point to the shared layered layout for scripts and USTRUCT-based adapters.
UCLASS()
class GRAPHDSL_API UGraphDslLayoutLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// Result indices correspond to Nodes; pinned entries retain Position.
	UFUNCTION(BlueprintCallable, Category = "GraphDsl")
	static TArray<FIntPoint> RunLayeredLayout(
		const TArray<FGraphDslLayoutNode>& Nodes,
		const TArray<FGraphDslLayoutEdge>& Edges);

	// Nested variant: each cluster maps to its parent box or INDEX_NONE. Empty selects flat layout.
	UFUNCTION(BlueprintCallable, Category = "GraphDsl")
	static TArray<FIntPoint> RunLayeredLayoutNested(
		const TArray<FGraphDslLayoutNode>& Nodes,
		const TArray<FGraphDslLayoutEdge>& Edges,
		const TArray<int32>& ClusterParents);
};
