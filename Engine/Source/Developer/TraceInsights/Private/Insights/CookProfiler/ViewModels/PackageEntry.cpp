// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PackageEntry.h"

// TraceServices
#include "TraceServices/Model/CookProfilerProvider.h"

namespace UE::Insights::CookProfiler
{

////////////////////////////////////////////////////////////////////////////////////////////////////

FPackageEntry::FPackageEntry(const TraceServices::FPackageData& PackageData)
	: Id(PackageData.Id)
	, Name(PackageData.Name)
	, LoadTimeIncl(PackageData.LoadTimeIncl)
	, LoadTimeExcl(PackageData.LoadTimeExcl)
	, SaveTimeIncl(PackageData.SaveTimeIncl)
	, SaveTimeExcl(PackageData.SaveTimeExcl)
	, BeginCacheForCookedPlatformDataIncl(PackageData.BeginCacheForCookedPlatformDataIncl)
	, BeginCacheForCookedPlatformDataExcl(PackageData.BeginCacheForCookedPlatformDataExcl)
	, IsCachedCookedPlatformDataLoadedIncl(PackageData.IsCachedCookedPlatformDataLoadedIncl)
	, IsCachedCookedPlatformDataLoadedExcl(PackageData.IsCachedCookedPlatformDataLoadedExcl)
	, AssetClass(PackageData.AssetClass)
{
}

////////////////////////////////////////////////////////////////////////////////////////////////////

} // namespace UE::Insights::CookProfiler
