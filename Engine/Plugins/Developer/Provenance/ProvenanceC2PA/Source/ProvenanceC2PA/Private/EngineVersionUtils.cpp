// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EngineVersionUtils.h"

#include "Misc/EngineVersion.h"
#include "TestInterface/EngineVersionTestAPI.h"

#if WITH_AUTOMATION_WORKER
namespace UE::ProvenanceC2PA::TestInterface
{
// Defined beside the one thing that reads it, rather than in a file of its own, so that neither can be found without
// the other.
PROVENANCEC2PA_API TOptional<FEngineVersion> OverrideTestEngineVersion;
}
#endif // WITH_AUTOMATION_WORKER

namespace UE::ProvenanceC2PA::EngineVersionUtils
{
const FEngineVersion& GetEngineVersion()
{
	// By reference on both paths: the override is a global and FEngineVersion::Current hands back a static, so neither
	// can go away under a caller.
#if WITH_AUTOMATION_WORKER
	if (TestInterface::OverrideTestEngineVersion.IsSet())
	{
		return *TestInterface::OverrideTestEngineVersion;
	}
#endif

	return FEngineVersion::Current();
}
}
