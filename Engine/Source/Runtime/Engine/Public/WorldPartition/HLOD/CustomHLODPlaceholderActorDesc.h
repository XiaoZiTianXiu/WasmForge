// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

UE_DEPRECATED_HEADER(5.8, "Use WorldPartition/HLOD/HLODSourceCellPlaceholderActorDesc.h instead of WorldPartition/HLOD/CustomHLODPlaceholderActorDesc.h")
#include "WorldPartition/HLOD/HLODSourceCellPlaceholderActorDesc.h"

#if WITH_EDITOR
UE_DEPRECATED(5.8, "FCustomHLODPlaceholderActorDesc has been renamed to FHLODSourceCellPlaceholderActorDesc")
typedef FHLODSourceCellPlaceholderActorDesc FCustomHLODPlaceholderActorDesc;
#endif
