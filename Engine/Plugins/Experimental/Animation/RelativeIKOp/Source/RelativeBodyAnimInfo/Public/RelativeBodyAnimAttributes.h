// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/Array.h"
#include "Math/Transform.h"
#include "UObject/NameTypes.h"
#include "UObject/ScriptMacros.h"

#include "RelativeBodyAnimAttributes.generated.h"

// Constraint type for pair constraints
// TODO: Probably need to store more info in order to capture non-floor constraints that aren't Full
UENUM(BlueprintType)
enum class ERelativeIKNodeConstraintType : uint8
{
	Full = 0,
	Normal = 1,
	InPlane = 2,
	Default = Full,
};

// Graph node, a single body or prop (vert per-edge/framedata) at a single bone
// NOTE: Multiple edges can reference a node
USTRUCT(BlueprintType)
struct FRelativeIKNodeInfo
{
	GENERATED_BODY()

	// Bone name associated with this node
	UPROPERTY()
	FName BoneName = NAME_None;
	// Local body/prop transform
	UPROPERTY()
	FTransform LocalOffsetTfm = FTransform::Identity;
	// Is this a fixed (e.g. body bone)
	UPROPERTY()
	bool bIsFixed = false;
	// Don't retarget transform
	UPROPERTY()
	bool bAttachBone = false;
	// Allow scaling
	UPROPERTY()
	bool bAllowScale = false;
};

// Represents one endpoint of an edge: the node this end of the edge attaches to.
// Two FRelativeIKEdgeNodeInfo entries per edge (EdgeNodeIdx = 2*EdgeIdx + [0,1])
USTRUCT(BlueprintType)
struct FRelativeIKEdgeNodeInfo
{
	GENERATED_BODY()

	// Node info index
	UPROPERTY()
	int8 NodeIndex = INDEX_NONE;
};

USTRUCT(BlueprintType)
struct FRelativeIKPairInfo
{
	GENERATED_BODY()

	// NOTE: No edge-node references since we always organize edges/pair endpoints as EdgeNodeIdx = 2*EdgeIdx + [0,1]

	// Does this edge contribute to pelvic motion op
	UPROPERTY()
	bool bContributeToPelvisMotion = false;
	// Constraint type of this pair, constraint type is always on the fixed node (currently 2*EdgeIdx + 1)
	// TODO: Can/should we allow interacting constraints (e.g. movable planar constraints, etc.)
	UPROPERTY()
	ERelativeIKNodeConstraintType ConstraintType = ERelativeIKNodeConstraintType::Full;
	// Plane normal for planar constraints (currently fixed) in local bone/body space
	UPROPERTY()
	FVector3f PlaneNormal = FVector3f::ZeroVector;
};

USTRUCT(BlueprintType)
struct FRelativeIKGraphInfo
{
	GENERATED_BODY()

	// TODO: Compute (crc32) hash on framedata during bake
	// A (semi-)unique ID for detecting anim change/reset
	UPROPERTY()
	uint32 UID = 0;

	// Per node info (one per-goal/bone etc.)
	UPROPERTY()
	TArray<FRelativeIKNodeInfo> Nodes;
	// Per edge info, defines constraint pairs (EdgeIdx = EdgeNodeIdx / 2)
	UPROPERTY()
	TArray<FRelativeIKPairInfo> Edges;
	// Per edge-node info (2 per-edge, EdgeNodeIdx = 2*EdgeIdx + [0 or 1])
	// TODO: Currently just ties back to node info, can simplify to int if don't need more data
	UPROPERTY()
	TArray<FRelativeIKEdgeNodeInfo> EdgeNodes;
};

USTRUCT(BlueprintType)
struct FRelativeIKFrameData
{
	GENERATED_BODY()

	// Matches EdgeNodes (2 per-edge, frame local ref points)
	UPROPERTY()
	TArray<FVector3f> LocalPairPts;
};
