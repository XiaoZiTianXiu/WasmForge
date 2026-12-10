// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ConcertIdentifierTableData.generated.h"

USTRUCT()
struct FConcertLocalIdentifierState
{
	GENERATED_BODY()

	void Reset(const int32 NewSize = 0)
	{
		MappedNames.Reset(NewSize);
	}

	void Empty(const int32 Slack = 0)
	{
		MappedNames.Empty(Slack);
	}

	bool IsEmpty() const
	{
		return MappedNames.Num() == 0;
	}

	UPROPERTY()
	TArray<FString> MappedNames;
};
