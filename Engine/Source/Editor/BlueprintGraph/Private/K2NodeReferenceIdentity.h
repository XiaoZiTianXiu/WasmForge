// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "UObject/NameTypes.h"

struct FKey;

namespace UE::BlueprintGraph::Private
{
	/** Removes the leading Family from Identity into OutValue; false with OutError when Identity does not start with it. */
	inline bool RemoveReferenceFamily(const FString& Family, const FString& Identity, FString& OutValue, FString& OutError)
	{
		if (!Identity.StartsWith(Family, ESearchCase::CaseSensitive))
		{
			OutError = FString::Printf(TEXT("\"%s\" does not start with \"%s\"."), *Identity, *Family);
			return false;
		}
		OutValue = Identity.Mid(Family.Len());
		return true;
	}

	/** False with OutError when Text is too long to become an FName, which the key, action or asset an identity names is stored as. */
	inline bool CheckReferenceNameLength(const FString& Text, FString& OutError)
	{
		if (Text.Len() < NAME_SIZE)
		{
			return true;
		}
		OutError = FString::Printf(TEXT("\"%s...\" is %d characters long; a name can hold at most %d."), *Text.Left(40), Text.Len(), NAME_SIZE - 1);
		return false;
	}

	/**
	 * Finds Value among the mapping names a node's palette offers, matched like the FName it is stored as, into OutName as the input
	 * settings spell it; false with OutError when the palette does not offer it.
	 */
	inline bool FindOfferedMappingName(const TArray<FName>& Offered, const FString& Value, const TCHAR* MappingKind, FName& OutName, FString& OutError)
	{
		const FName Name(*Value);
		if (const FName* Found = Offered.FindByKey(Name))
		{
			OutName = *Found;
			return true;
		}
		OutError = FString::Printf(TEXT("\"%s\" names no %s mapping the palette offers; add one in Project Settings > Input (deprecated mappings are not offered while deprecation warnings are on)."),
			*Value, MappingKind);
		return false;
	}

	/** The refusal of a key node whose Family does not offer Key, saying why (WhyNot) and naming the key family that offers it, if any. */
	FString UnofferedKeyError(const FKey& Key, const FString& Family, const FString& WhyNot);
}
