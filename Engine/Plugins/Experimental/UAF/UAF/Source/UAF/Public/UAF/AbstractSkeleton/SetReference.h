// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AbstractSkeletonSetCollection.h"

#include "SetReference.generated.h"

// FUAFSetReference can be used to store a stable reference to a particular set in a particular set collection.
USTRUCT()
struct FUAFSetReference
{
	GENERATED_BODY()
		
	UPROPERTY(EditAnywhere, Category=Default)
	TWeakObjectPtr<const UAbstractSkeletonSetCollection> SetCollection;
		
	UPROPERTY(EditAnywhere, Category=Default)
	FUAFSetGuid SetGuid;
	
	FUAFSetReference() = default;
	
	FUAFSetReference(TWeakObjectPtr<const UAbstractSkeletonSetCollection> InSetCollection, FUAFSetGuid InSetGuid)
		: SetCollection(InSetCollection)
		, SetGuid(InSetGuid)
	{
	}
	
	FName FindName() const
	{
		return SetCollection.IsValid() ? SetCollection->FindSetName(SetGuid): NAME_None;
	}

	[[nodiscard]] bool IsValid() const
	{
		return SetCollection.IsValid() && SetGuid.IsValid();
	}
	
	bool operator==(const FUAFSetReference& Other) const
	{
		return SetCollection == Other.SetCollection && SetGuid == Other.SetGuid;
	}
	
	bool operator!=(const FUAFSetReference& Other) const
	{
		return !(*this == Other);
	}
};