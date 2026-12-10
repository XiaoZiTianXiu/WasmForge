// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	UObjectClusters.h: Unreal UObject Cluster helper functions
=============================================================================*/

#pragma once

#include "Containers/Array.h"
#include "CoreMinimal.h"
#include "Misc/Build.h"

class FString;

#ifndef UE_GCCLUSTER_VERBOSE_LOGGING
#define UE_GCCLUSTER_VERBOSE_LOGGING (0 && !UE_BUILD_SHIPPING)
#endif

#if !UE_BUILD_SHIPPING

// Dumps a single cluster to log
COREUOBJECT_API void DumpClusterToLog(const struct FUObjectCluster& Cluster, bool bHierarchy, bool bIndexOnly);

// Dumps all clusters to log.
COREUOBJECT_API void ListClusters(const TArray<FString>& Args);

// Attempts to find clusters with no references to them
COREUOBJECT_API void FindStaleClusters(const TArray<FString>& Args);

#endif // !UE_BUILD_SHIPPING

// Whether object clusters can be created or not.
bool CanCreateObjectClusters();
