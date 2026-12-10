// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Misc/DateTime.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/NameTypes.h"

#include <type_traits>

namespace UE::AssetProvenance
{
/**
 * Describes one action while it is being recorded, saying as much or as little as the caller knows.
 *
 * Handed to a callback rather than constructed by the caller, so that an action is assembled and recorded in one call.
 * There is no half-written action to hold on to, and nothing to record afterwards and forget. **Do not keep the
 * reference**: it stops being valid when the callback returns.
 *
 * How the work was performed is not settable here. That is stated by which method is being called and by the vocabulary
 * it takes, so that a caller cannot describe an edit one way and record it another. @see IManifestBuilder.
 *
 * Every setter hands the builder back, so a callback body may read as one statement:
 *
 *		Builder.SetDescription(TEXT("Recoloured the roof material")).SetTimeToNow();
 *
 * @see IActionBuilder, which adds ingredients for the actions that may name them.
 */
class IActionMetaDataBuilder
{
public:

	/**
	 * @param InDescription What was done, in words meant for a person to read. Replaces any previous description.
	 *
	 * Free text that nothing validates against what actually changed, so it is only as trustworthy as whoever signs the
	 * manifest it ends up in.
	 */
	virtual IActionMetaDataBuilder& SetDescription(FString InDescription) = 0;

	/**
	 * Stamps the action with the time it is being recorded.
	 *
	 * Reads the clock in UTC, because that is what a recorded time is taken to be. Note that nothing validates it: it
	 * says when we believe the work happened rather than proving when it did.
	 */
	virtual IActionMetaDataBuilder& SetTimeToNow() = 0;

	/**
	 * @param InTimeUtc When the work happened, in UTC.
	 *
	 * A local time passed here is published as though it were UTC, because what a manifest carries is the value with a
	 * UTC marker appended rather than an offset worked out from the value. @see SetTimeToNow for the usual case.
	 */
	virtual IActionMetaDataBuilder& SetTimeUtc(FDateTime InTimeUtc) = 0;

	/**
	 * @param InTag Unreal's own label for this action, which means nothing to the provenance standard and is read back
	 * only by Unreal. Adding one twice adds it once.
	 */
	virtual IActionMetaDataBuilder& AddTag(FName InTag) = 0;

	/**
	 * Attaches reflected data describing what the tool performing the action did.
	 *
	 * @param InData The struct to record. Its own type is recorded with it, so a reader resolves it without being told
	 * which struct to expect.
	 * @param InIdentifier Names the entry, so that one action can carry data from more than one tool. Adding twice under
	 * one identifier keeps the last, and identifiers are matched without regard to case - two that differ only in case
	 * are one entry, spelt as it was first added.
	 *
	 * Defaults to InData's struct name, which is the short name and therefore one two modules can both define. Pass an
	 * identifier of your own where data from elsewhere may end up on the same action.
	 */
	virtual IActionMetaDataBuilder& AddCustomData(FInstancedStruct InData, FString InIdentifier = FString()) = 0;

	/**
	 * Attaches any reflected struct, without the caller having to wrap it first.
	 *
	 * Constrained so that passing an FInstancedStruct reaches the overload above rather than wrapping one inside
	 * another.
	 */
	template<typename StructType> requires (!std::is_same_v<std::decay_t<StructType>, FInstancedStruct>)
	IActionMetaDataBuilder& AddCustomData(const StructType& InData, FString InIdentifier = FString())
	{
		return AddCustomData(FInstancedStruct::Make(InData), MoveTemp(InIdentifier));
	}

	/**
	 * Like AddCustomData, but the data is stored in a backend at signing and the manifest only references it.
	 * @param InIdentifier Same rules as AddCustomData; defaults to InData's struct name. Adding public data under the same
	 * identifier afterwards replaces this entry and makes it public.
	 */
	virtual IActionMetaDataBuilder& AddSensitiveCustomData(FInstancedStruct InData, FString InIdentifier = FString()) = 0;

	/** @see AddCustomData's template, which this mirrors. */
	template<typename StructType> requires (!std::is_same_v<std::decay_t<StructType>, FInstancedStruct>)
	IActionMetaDataBuilder& AddSensitiveCustomData(const StructType& InData, FString InIdentifier = FString())
	{
		return AddSensitiveCustomData(FInstancedStruct::Make(InData), MoveTemp(InIdentifier));
	}

	virtual ~IActionMetaDataBuilder() = default;
};
}
