// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/NameTypes.h"
#include "AvaSequenceName.generated.h"

USTRUCT(BlueprintType, DisplayName="Motion Design Sequence Name")
struct FAvaSequenceName
{
	GENERATED_BODY()

	FAvaSequenceName() = default;

	FAvaSequenceName(FName InSequenceName)
		: Name(InSequenceName)
	{
	}

	AVALANCHESEQUENCE_API bool SerializeFromMismatchedTag(const FPropertyTag& InPropertyTag, FStructuredArchive::FSlot InSlot);

	bool IsNone() const
	{
		return Name.IsNone();
	}

	operator FName() const
	{
		return Name;
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion Design Sequence")
	FName Name;
};

template<>
struct TStructOpsTypeTraits<FAvaSequenceName> : public TStructOpsTypeTraitsBase2<FAvaSequenceName>
{
	enum
	{
		WithStructuredSerializeFromMismatchedTag = true,
	};
};
