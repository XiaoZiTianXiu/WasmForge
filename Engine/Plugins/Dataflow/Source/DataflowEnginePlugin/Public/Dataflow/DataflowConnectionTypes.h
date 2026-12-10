// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

#include "DataflowConnectionTypes.generated.h"


USTRUCT(BlueprintType)
struct FCollectionAttributeKey
{
	GENERATED_USTRUCT_BODY()
public:
	FCollectionAttributeKey() : Attribute(""), Group("") {}
	FCollectionAttributeKey(FString InAttribute, FString InGroup)
		: Attribute(InAttribute), Group(InGroup) {}
	TPair<FName, FName> GetNamedKey() { return { FName(Attribute), FName(Group) }; }

	UPROPERTY(EditAnywhere, Category = "Collection Key")
	FString Attribute;

	UPROPERTY(EditAnywhere, Category = "Collection Key")
	FString Group;
};
