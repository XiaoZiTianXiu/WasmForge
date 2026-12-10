// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "ProfilingDebugging/AssetMetadataTrace.h"

////////////////////////////////////////////////////////////////////////////////////////////////////
#if UE_TRACE_ASSET_METADATA_ENABLED

UE_TRACE_CHANNEL_DEFINE(AssetMetadataChannel,
	"Annotates other trace events with the asset/package they belong to (name, class, package, package-id->name mapping); "
	"consumed by TraceServices' MetadataProvider so other tools can group/filter events by asset.");
UE_TRACE_METADATA_EVENT_DEFINE(Asset);
UE_TRACE_METADATA_EVENT_DEFINE(PackageId)

UE_TRACE_EVENT_DEFINE(Package, PackageMapping);

#endif // UE_TRACE_ASSET_METADATA_ENABLED
