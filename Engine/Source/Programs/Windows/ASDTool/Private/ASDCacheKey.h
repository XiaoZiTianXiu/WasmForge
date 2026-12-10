// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IO/IoHash.h"

namespace UE::DerivedData { struct FCacheKey; }
namespace UE::DerivedData { class FCacheBucket; }
namespace UE::DerivedData { class FCacheRecord; }
namespace UE::DerivedData { class FCacheRecordBuilder; }

namespace ASDCore
{
	struct FASDCompileJobCommon;
	struct FASDCompileJobItem;
}

namespace ASDTool
{

struct FSODBEntry;
struct FPSDBEntry;

//--------------------------------------------------------------------------------------------------
// Cache key composition for ASD PSDB DDC caching.
//
// CacheKey = ComposePSODecCacheKey(ComputeGlobalInputHash(...), Entry).
// Global covers IHV/Family/ABI + plugin + AgilitySDK DLL bytes + FormatVersion.
// Per-PSO covers Key/Version/bIsGraphics + RootSigData + StageDXBC[*] + GraphicsState +
// InputElements (graphics only).
//
// Engine version, app name, and AppDesc are deliberately NOT in the key: PSO blobs depend on
// the IHV pipeline, not the host engine, and including them would break cross-stream dedup
//--------------------------------------------------------------------------------------------------

/** Per-job global input hash. Returns FIoHash{} on failure (missing plugin / AgilitySDK DLL). */
FIoHash ComputeGlobalInputHash(
	const ASDCore::FASDCompileJobCommon& Common,
	const ASDCore::FASDCompileJobItem&   Job);

/** Combine the global + per-PSO hashes into a final FCacheKey. */
UE::DerivedData::FCacheKey ComposePSODecCacheKey(const FIoHash& GlobalInputHash, const FSODBEntry& Entry);

/** Build / decode the FCacheRecord that wraps an FPSDBEntry. One value per PSDB vals row,
 *  meta carries GroupKey + GroupVersion + ValueKeys[] + Types[]. */
UE::DerivedData::FCacheRecord BuildCacheRecord(const UE::DerivedData::FCacheKey& Key, const FPSDBEntry& Pso);
bool DecodeCacheRecord(const UE::DerivedData::FCacheRecord& Record, FPSDBEntry& OutPso);

} // namespace ASDTool
