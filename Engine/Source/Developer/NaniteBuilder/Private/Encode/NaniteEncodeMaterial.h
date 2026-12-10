// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace Nanite
{

class FCluster;

uint32 CalcMaterialTableSize(const FCluster& Cluster);
uint32 PackMaterialInfo(const FCluster& Cluster, TArray<uint32>& OutMaterialTable, uint32 MaterialTableStartOffset);
	
void BuildMaterialRanges(TArray<FCluster>& Clusters);

void PrintMaterialRangeStats(const TArray<FCluster>& Clusters);
	
}
