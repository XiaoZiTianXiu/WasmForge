// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ZoneGraphDelegates.h"
#include "CoreMinimal.h"

namespace UE
{
namespace ZoneGraphDelegates
{

#if WITH_EDITOR
FOnZoneGraphDataBuildDone ZONEGRAPH_API OnZoneGraphDataBuildDone;
FOnZoneGraphTagsChanged ZONEGRAPH_API OnZoneGraphTagsChanged;
FOnZoneGraphLaneProfileChanged ZONEGRAPH_API OnZoneGraphLaneProfileChanged;
FOnZoneGraphBuildSettingsChanged ZONEGRAPH_API OnZoneGraphBuildSettingsChanged;
FOnZoneGraphRequestRebuild OnZoneGraphRequestRebuild;
#endif

FOnZoneGraphData ZONEGRAPH_API OnPostZoneGraphDataAdded;
FOnZoneGraphData ZONEGRAPH_API OnPreZoneGraphDataRemoved;

} // ZoneGraphDelegates
} // UE
