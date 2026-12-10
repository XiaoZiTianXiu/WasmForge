// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Misc/EngineVersion.h"
#include "UObject/ObjectMacros.h"

#include "EngineIdentity.generated.h"

/**
 * Which engine build recorded something, taken apart into the values it is made of.
 *
 * Kept in pieces rather than as the string FEngineVersion prints, because a reader that wants the changelist should not
 * have to parse a version out of "5.6.0-12345678+++UE5+Release-5.6" to get at it.
 *
 * The branch is always filled in, because noticing that a build changed means comparing the whole of it. Whether it
 * ever leaves this struct is FEngineIdentitySettings::bIncludeBranchName's decision, applied both where a manifest is
 * written and where one is read back. @see FHistoryUnrealReaderC2PA
 *
 * At global scope with the plugin's name on it because UHT has no support for a reflected type inside a namespace. Use
 * the alias below, not this name.
 */
USTRUCT()
struct FProvenanceC2PA_EngineIdentity
{
	GENERATED_BODY()

	UPROPERTY()
	uint32 Major = 0;

	UPROPERTY()
	uint32 Minor = 0;

	UPROPERTY()
	uint32 Patch = 0;

	UPROPERTY()
	uint32 Changelist = 0;

	/**
	 * The stream the build came from, which is what makes its changelist unambiguous.
	 *
	 * Spelt as FEngineVersion spells it - ++Depot+Stream rather than //Depot/Stream - so that a build read back out of
	 * here is the build that was written into it, and so that this and claim_generator_info say the same thing.
	 */
	UPROPERTY()
	FString Branch;

	/** @return Whether a build has recorded itself here. No engine has major version zero. */
	bool IsSet() const
	{
		return Major != 0;
	}

	friend bool operator==(const FProvenanceC2PA_EngineIdentity& InLeft, const FProvenanceC2PA_EngineIdentity& InRight)
	{
		// The branch compared case sensitively, because FString's default is not: two branches spelt differently are two
		// branches.
		return InLeft.Major == InRight.Major
			&& InLeft.Minor == InRight.Minor
			&& InLeft.Patch == InRight.Patch
			&& InLeft.Changelist == InRight.Changelist
			&& InLeft.Branch.Equals(InRight.Branch, ESearchCase::CaseSensitive);
	}
};

namespace UE::ProvenanceC2PA
{
using FEngineIdentity = FProvenanceC2PA_EngineIdentity;

namespace EngineIdentityUtils
{
/** @return What the build running right now is, as EngineVersionUtils::GetEngineVersion answers it. */
FEngineIdentity MakeFromRunningEngine();

/** @return InIdentity as the version type the read API hands out. */
FEngineVersion ToEngineVersion(const FEngineIdentity& InIdentity);
}
}
