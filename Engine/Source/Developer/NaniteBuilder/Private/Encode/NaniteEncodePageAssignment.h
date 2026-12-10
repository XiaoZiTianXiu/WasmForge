// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace Nanite
{

class FClusterDAG;
struct FEncodingInfo;
struct FPage;
struct FClusterGroupPart;
struct FPageRangeKey;

bool AssignClustersToPages(
	FClusterDAG& ClusterDAG,
	TArray<FPageRangeKey>& PageRangeLookup,
	const TArray<FEncodingInfo>& EncodingInfos,
	TArray<FPage>& Pages,
	TArray<FClusterGroupPart>& Parts,
	const uint32 MaxRootPages);

}
