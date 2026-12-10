// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Read/Json/ActionCache.h"

#include "Dom/JsonObject.h"

#if WITH_C2PA
#include "C2pa/Store/WorkingStoreJsonUtils.h"
#endif // WITH_C2PA

namespace UE::ProvenanceC2PA
{
FActionCache::FActionCache(const FJsonObject& InManifest)
{
#if WITH_C2PA
	for (const TArray<TSharedPtr<FJsonObject>>& Section : WorkingStoreJsonUtils::FindActionSections(InManifest))
	{
		Actions.Append(Section);
	}
#endif // WITH_C2PA
}

TConstArrayView<TSharedPtr<FJsonObject>> FActionCache::GetActions() const
{
	return Actions;
}

TSharedPtr<FJsonObject> FActionCache::FindAction(int32 InIndex) const
{
	return Actions.IsValidIndex(InIndex) ? Actions[InIndex] : nullptr;
}

TSharedPtr<FJsonObject> FActionCache::FindActionOfType(int32 InIndex, const TCHAR* InActionName) const
{
	const TSharedPtr<FJsonObject> Action = FindAction(InIndex);

	FString ActionName;
	if (!Action || !Action->TryGetStringField(TEXT("action"), ActionName)
		|| !ActionName.Equals(InActionName, ESearchCase::CaseSensitive))
	{
		return nullptr;
	}

	return Action;
}
}
