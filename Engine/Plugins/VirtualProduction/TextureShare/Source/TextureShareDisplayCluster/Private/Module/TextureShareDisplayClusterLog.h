// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"


#if TEXTURESHAREDISPLAYCLUSTER_DEBUGLOG
// Enable extra log
#define UE_TS_LOG(CategoryName, Verbosity, Format, ...)\
	UE_LOG(CategoryName, Verbosity, Format, ##__VA_ARGS__)

#else
// Disable extra log
#define UE_TS_LOG(CategoryName, Verbosity, Format, ...)
#endif

// Plugin-wide log categories
#if UE_BUILD_SHIPPING
DECLARE_LOG_CATEGORY_EXTERN(LogTextureShareDisplayCluster, Warning, Warning);
DECLARE_LOG_CATEGORY_EXTERN(LogTextureShareDisplayClusterProjection, Warning, Warning);
DECLARE_LOG_CATEGORY_EXTERN(LogTextureShareDisplayClusterPostProcess, Warning, Warning);
#else
DECLARE_LOG_CATEGORY_EXTERN(LogTextureShareDisplayCluster, Log, All);
DECLARE_LOG_CATEGORY_EXTERN(LogTextureShareDisplayClusterProjection, Log, All);
DECLARE_LOG_CATEGORY_EXTERN(LogTextureShareDisplayClusterPostProcess, Log, All);
#endif
