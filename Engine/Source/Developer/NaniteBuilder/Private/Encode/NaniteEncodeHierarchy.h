// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace Nanite
{

struct FResources;
class FClusterDAG;
struct FPage;
struct FClusterGroupPart;
struct FEncodingInfo;

void BuildHierarchies(
	FResources& Resources,
	const FClusterDAG& ClusterDAG,
	TArray<FPage>& Pages,
	TArray<FClusterGroupPart>& Parts,
	TArray<FEncodingInfo>& EncodingInfos,
	uint32 NumMeshes
);

void CalculateFinalPageHierarchyDepth(const FResources& Resources, TArray<FPage>& Pages);

}
