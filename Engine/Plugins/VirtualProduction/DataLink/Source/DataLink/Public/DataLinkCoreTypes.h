// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "DataLinkCoreTypes.generated.h"

USTRUCT(BlueprintType)
struct FDataLinkString
{
	GENERATED_BODY()

	friend uint32 GetTypeHash(const FDataLinkString& InString)
	{
		return GetTypeHash(InString.Value);
	}

	bool operator==(const FDataLinkString& InString) const
	{
		return Value == InString.Value;
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Data Link")
	FString Value;
};

template<>
struct TStructOpsTypeTraits<FDataLinkString> : public TStructOpsTypeTraitsBase2<FDataLinkString>
{
	enum
	{
		WithIdenticalViaEquality = true
	};
};
