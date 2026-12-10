// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Iris/Serialization/NetSerializer.h"
#include "GameplayEffectTypes.h"
#include "Iris/ReplicationState/PropertyReplicationState.h"
#include "Iris/ReplicationSystem/ReplicationFragment.h"

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "GameFramework/Actor.h"

#include "GameplayTagCountContainerNetSerializer.generated.h"

USTRUCT()
struct FGameplayTagCountContainerNetSerializerConfig : public FNetSerializerConfig
{
GENERATED_BODY()
};

USTRUCT()
struct FNetGameplayTagCountContainerStateForNetSerialize
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FGameplayTagCountItem> TagStates;

	void CopyFromTagCountContainer(const FGameplayTagCountContainer& Container);

	bool operator== (const FNetGameplayTagCountContainerStateForNetSerialize& Other) const
	{
		return TagStates == Other.TagStates;
	}
};

namespace UE::Net
{

UE_NET_DECLARE_SERIALIZER(FGameplayTagCountContainerNetSerializer, GAMEPLAYABILITIES_API);

}
