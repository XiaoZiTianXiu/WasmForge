// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "Misc/DateTime.h"
#include "Misc/Optional.h"
#include "Provenance/Data/Unreal/UnrealActionData.h"
#include "Provenance/Interface/Write/IActionMetaDataBuilder.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/NameTypes.h"
#include "UnrealActionDataUtils.h"

#include <type_traits>

namespace UE::AssetProvenance
{
/**
 * Collects what an action says about itself, for whichever of the builder interfaces is being handed out.
 *
 * A template rather than a base class because IActionBuilder derives from IActionMetaDataBuilder: implementing the
 * metadata setters once in a class of their own would make any builder that also takes ingredients inherit that interface
 * twice. Parameterising on the interface keeps one implementation and one path to it.
 *
 * Standard-agnostic, and deliberately so - none of this reaches a manifest. A provenance standard derives from
 * TActionMetaDataBuilder<IActionBuilder> to add the ingredient half, and reads Data once the callback has returned.
 */
template<typename BuilderInterfaceType> requires std::is_base_of_v<IActionMetaDataBuilder, BuilderInterfaceType>
class TActionMetaDataBuilder : public BuilderInterfaceType
{
public:

	/** What has been said so far. Read it after the callback has run; the setters are conveniences over it rather than a gate in front of it. */
	FUnrealActionData Data;

	/** Keys of Data.CustomData that AddSensitiveCustomData added. Read by the provenance standard once the callback has run. */
	TSet<FString> SensitiveCustomDataIds;

	/** Overriding one AddCustomData would otherwise hide the templated one, so a caller holding this type directly could not pass a bare struct. */
	using BuilderInterfaceType::AddCustomData;

	/** Same reason as AddCustomData's using above. */
	using BuilderInterfaceType::AddSensitiveCustomData;

	virtual IActionMetaDataBuilder& SetDescription(FString InDescription) override
	{
		Data.Description = MoveTemp(InDescription);
		return *this;
	}

	virtual IActionMetaDataBuilder& SetTimeToNow() override
	{
		// UtcNow rather than Now, because ToIso8601 appends a UTC marker instead of working an offset out of the value, so
		// a local time would be published as though it were UTC.
		Data.TimeUtc = FDateTime::UtcNow();
		return *this;
	}

	virtual IActionMetaDataBuilder& SetTimeUtc(FDateTime InTimeUtc) override
	{
		Data.TimeUtc = InTimeUtc;
		return *this;
	}

	virtual IActionMetaDataBuilder& AddTag(FName InTag) override
	{
		Data.Tags.AddUnique(InTag);
		return *this;
	}

	virtual IActionMetaDataBuilder& AddCustomData(FInstancedStruct InData, FString InIdentifier) override
	{
		const TOptional<FString> Recorded = UnrealActionDataUtils::AddCustomData(Data, MoveTemp(InData), MoveTemp(InIdentifier));
		if (Recorded)
		{
			// The public entry replaced whatever was recorded under this identifier, including a sensitive one.
			SensitiveCustomDataIds.Remove(*Recorded);
		}
		return *this;
	}

	virtual IActionMetaDataBuilder& AddSensitiveCustomData(FInstancedStruct InData, FString InIdentifier) override
	{
		const TOptional<FString> Recorded = UnrealActionDataUtils::AddCustomData(Data, MoveTemp(InData), MoveTemp(InIdentifier));
		if (Recorded)
		{
			SensitiveCustomDataIds.Add(*Recorded);
		}
		return *this;
	}
};

/** The builder handed to an action that cannot name ingredients, which is every action but a placement and a generative creation. */
using FActionMetaDataBuilder = TActionMetaDataBuilder<IActionMetaDataBuilder>;
}
