// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Misc/DateTime.h"
#include "Misc/Optional.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"

#include "RecordedActionData.generated.h"

/**
 * What every recorded action carries whatever kind it is - a reflected mirror of UE::AssetProvenance::FUnrealActionData.
 *
 * Mirrored because the public struct holds a TOptional, which cannot be a UPROPERTY, and this has to survive being
 * written into the asset. Nothing here is C2PA's: it is the description, time, tags and custom data a caller supplied,
 * held until a manifest is built from them.
 *
 * At global scope with the plugin's name on it because UHT has no support for a reflected type inside a namespace. Use
 * the alias below, not this name.
 */
USTRUCT()
struct FProvenanceC2PA_RecordedActionData
{
	GENERATED_BODY()

	/** What the caller said this action did. Empty where they said nothing. */
	UPROPERTY()
	FString Description;

	/**
	 * When the work was done, in UTC, and zero ticks where the caller stated no time.
	 *
	 * A sentinel rather than a companion flag: the public API's TOptional has one state for "unset", and two fields that
	 * have to agree about it is one more thing that can disagree. No real timestamp lands on the first tick of year one.
	 */
	UPROPERTY()
	FDateTime TimeUtc = FDateTime(0);

	/** Tags the caller attached. Reach a manifest under Unreal's own namespaced parameter key. */
	UPROPERTY()
	TArray<FName> Tags;

	/**
	 * What the caller attached, exported when they attached it, keyed by the identifier they chose.
	 *
	 * Text rather than the struct itself, because text is the only thing this is ever turned into and the caller's
	 * struct is certainly there at the moment they hand it over. Whatever defined that struct may be gone by the time
	 * the manifest is built, and the text still reaches it intact. @see ActionCustomData::ToPayloadText.
	 */
	UPROPERTY()
	TMap<FString, FString> CustomData;

	/** Keys of CustomData the caller marked sensitive when recording. Signing may treat more keys as sensitive, per the settings and the analyzer. */
	UPROPERTY()
	TSet<FString> SensitiveCustomDataIds;

	/** @return When the work was done, or unset where the caller stated no time. @see TimeUtc for the sentinel this reads. */
	TOptional<FDateTime> GetTimeUtc() const
	{
		return TimeUtc.GetTicks() != 0 ? TOptional<FDateTime>(TimeUtc) : TOptional<FDateTime>();
	}
};

namespace UE::ProvenanceC2PA
{
using FRecordedActionData = FProvenanceC2PA_RecordedActionData;
}
