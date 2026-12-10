// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#define UE_API UAFANIMNODE_API

// When enabled, anim nodes will be aggregated into clusters to improve performance
// Clusters allows the runtime to cache various things and prefetch ahead
#define UE_UAF_ENABLE_ANIM_NODE_CLUSTERS 0

// When enabled, anim node clusters will output verbose logging
#define UE_UAF_ENABLE_ANIM_NODE_CLUSTER_LOGGING 0

// When enabled, anim node interface queries can be cached
#define UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING 0

// When enabled, we track more data when caching interface queries to detect false positives
#define UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING_DEBUG 0

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
namespace UE::UAF
{
	UE_API extern bool bEnableAnimNodeClusters;
}
#endif

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTER_LOGGING
#include "Logging/LogMacros.h"

DECLARE_LOG_CATEGORY_EXTERN(LogUAFAnimNodeCluster, Display, All);

#define UE_UAF_ANIM_NODE_CLUSTER_LOG(Verbosity, Format, ...) \
	UE_LOG(LogUAFAnimNodeCluster, Verbosity, (Format), ##__VA_ARGS__)
#else
#define UE_UAF_ANIM_NODE_CLUSTER_LOG(Verbosity, Format, ...)
#endif

#undef UE_API
