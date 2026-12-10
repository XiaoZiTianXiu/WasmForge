// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Utils/UnrealActionDataUtils.h"

#include "Containers/Map.h"
#include "LogAssetProvenance.h"
#include "Misc/AssertionMacros.h"
#include "Provenance/Data/Unreal/UnrealActionData.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Class.h"

namespace UE::AssetProvenance::ActionDataDetail
{
/**
 * @return The key InIdentifier would land on while being spelt differently, or null.
 *
 * An identifier that reads as a different name to a person is the same key to the map, which matches without regard to
 * case. Linear because an action carries a handful of entries and the alternative is a second index to keep in step.
 */
static const FString* FindKeyDifferingByCase(const TMap<FString, FInstancedStruct>& InCustomData, const FString& InIdentifier)
{
	for (const TPair<FString, FInstancedStruct>& Entry : InCustomData)
	{
		if (Entry.Key == InIdentifier && !Entry.Key.Equals(InIdentifier, ESearchCase::CaseSensitive))
		{
			return &Entry.Key;
		}
	}

	return nullptr;
}
}

namespace UE::AssetProvenance::UnrealActionDataUtils
{
TOptional<FString> AddCustomData(FUnrealActionData& InOutActionData, FInstancedStruct InData, FString InIdentifier)
{
	const UScriptStruct* const Struct = InData.GetScriptStruct();
	if (!Struct)
	{
		// Nothing to record, and without an identifier nothing to record it under either, so there is no entry to make.
		UE_LOGF(LogAssetProvenance, Warning, "An action cannot carry an empty struct as its data, so '%ls' was not attached.",
			InIdentifier.IsEmpty() ? TEXT("(unnamed)") : *InIdentifier);
		return {};
	}

	// The struct's own name, so that the common case of one struct per tool needs no identifier at all.
	const FString Identifier = InIdentifier.IsEmpty() ? Struct->GetName() : MoveTemp(InIdentifier);

	// Reported rather than left to be discovered: the entry below replaces the one already there and keeps that one's
	// spelling, so a caller who meant two entries silently gets one, named something they did not write.
	const FString* const ClashingKey = ActionDataDetail::FindKeyDifferingByCase(InOutActionData.CustomData, Identifier);
	if (ClashingKey)
	{
		UE_LOGF(LogAssetProvenance, Warning, "'%ls' differs only in case from '%ls', which one action cannot tell apart, so it replaced what was recorded as '%ls'.",
			*Identifier, **ClashingKey, **ClashingKey
			);
		ensureMsgf(false, TEXT("Custom data identifiers '%s' and '%s' differ only in case, so the action carries one entry rather than two."),
			*Identifier, **ClashingKey
			);
	}

	InOutActionData.CustomData.Add(Identifier, MoveTemp(InData));
	return Identifier;
}
}
