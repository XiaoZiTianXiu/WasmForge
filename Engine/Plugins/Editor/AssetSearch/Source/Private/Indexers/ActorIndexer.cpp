// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ActorIndexer.h"
#include "Utility/IndexerUtilities.h"
#include "GameFramework/Actor.h"
#include "SearchSerializer.h"

enum class EActorIndexerVersion
{
	Empty,
	Initial,

	// -----<new versions can be added above this line>-------------------------------------------------
	VersionPlusOne,
	LatestVersion = VersionPlusOne - 1
};

int32 FActorIndexer::GetVersion() const
{
	return (int32)EActorIndexerVersion::LatestVersion;
}

void FActorIndexer::IndexAsset(const UObject* InAssetObject, FSearchSerializer& Serializer) const
{
	const AActor* Actor = CastChecked<AActor>(InAssetObject);
	Serializer.BeginIndexingObject(Actor, TEXT("$self"));
	FIndexerUtilities::IterateIndexableProperties(Actor, [&Serializer](const FProperty* Property, const FString& Value) {
		Serializer.IndexProperty(Property, Value);
	});
	Serializer.EndIndexingObject();
}