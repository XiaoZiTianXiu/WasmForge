// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AbstractSkeletonLabelCollection.h"

#include "LabelReference.generated.h"

USTRUCT(BlueprintType)
struct FUAFLabelReference
{
	GENERATED_BODY()
		
	UPROPERTY(EditAnywhere, Category=Default)
	TObjectPtr<UAbstractSkeletonLabelCollection> LabelCollection;

	UPROPERTY(EditAnywhere, Category=Default)
	FUAFLabelGuid LabelGuid;
	
	FUAFLabelReference() = default;
	
	// TODO: Only allow label collections to be able to construct FUAFLabelReferences
	FUAFLabelReference(TObjectPtr<UAbstractSkeletonLabelCollection> InLabelCollection, FUAFLabelGuid InLabelGuid)
		: LabelCollection(InLabelCollection)
		, LabelGuid(InLabelGuid)
	{
	}
	
	FName FindName() const
	{
		return LabelCollection ? LabelCollection->FindLabelName(LabelGuid): NAME_None;
	}

	const UScriptStruct* FindType() const
	{
		return LabelCollection ? LabelCollection->FindLabelType(LabelGuid) : nullptr;
	}
	
	[[nodiscard]] bool IsValid() const
	{
		return LabelCollection && LabelGuid.IsValid();
	}
	
	bool operator==(const FUAFLabelReference& Other) const
	{
		return LabelCollection == Other.LabelCollection && LabelGuid == Other.LabelGuid;
	}
	
	bool operator!=(const FUAFLabelReference& Other) const
	{
		return !(*this == Other);
	}
};