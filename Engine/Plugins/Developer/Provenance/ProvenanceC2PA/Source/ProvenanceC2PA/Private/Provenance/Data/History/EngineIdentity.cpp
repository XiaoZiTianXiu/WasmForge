// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Data/History/EngineIdentity.h"

#include "EngineVersionUtils.h"
#include "Misc/EngineVersion.h"

namespace UE::ProvenanceC2PA::EngineIdentityUtils
{
FEngineIdentity MakeFromRunningEngine()
{
	const FEngineVersion& Version = EngineVersionUtils::GetEngineVersion();

	FEngineIdentity Identity;
	Identity.Major = Version.GetMajor();
	Identity.Minor = Version.GetMinor();
	Identity.Patch = Version.GetPatch();
	Identity.Changelist = Version.GetChangelist();

	// The descriptor, not GetBranch: that one swaps every '+' for a '/' on the way out, so a branch stored from it and
	// handed back to FEngineVersion comes out as a different branch. This is also the spelling claim_generator_info
	// carries, FEngineVersion::ToString printing the descriptor too, so the two places a manifest names a stream agree.
	Identity.Branch = Version.GetBranchDescriptor();
	return Identity;
}

FEngineVersion ToEngineVersion(const FEngineIdentity& InIdentity)
{
	// Narrowed rather than checked: a version component that does not fit in 16 bits is not one FEngineVersion could
	// have produced, and this only ever reads back what MakeFromRunningEngine wrote.
	return FEngineVersion(
		static_cast<uint16>(InIdentity.Major),
		static_cast<uint16>(InIdentity.Minor),
		static_cast<uint16>(InIdentity.Patch),
		InIdentity.Changelist,
		InIdentity.Branch
		);
}
}
