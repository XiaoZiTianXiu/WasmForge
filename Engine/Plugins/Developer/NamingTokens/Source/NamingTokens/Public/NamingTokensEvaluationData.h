// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/DateTime.h"

#include "NamingTokensEvaluationData.generated.h"

/**
 * Shared data across token evaluation.
 */
USTRUCT(BlueprintType)
struct FNamingTokensEvaluationData
{
	GENERATED_BODY()

public:
	FNamingTokensEvaluationData();

	/** Initialize any constant data that isn't safe to do so in the ctor, like DateTime. */
	void Initialize();
	
	/** The current date time. */
	UPROPERTY(BlueprintReadOnly, Category = "NamingTokens", meta = (IgnoreForMemberInitializationTest))
	FDateTime CurrentDateTime;

	/** An optional array of context objects for this evaluation. */
	UPROPERTY(BlueprintReadOnly, Category = "NamingTokens")
	TArray<TObjectPtr<UObject>> Contexts;

	/** If case sensitivity should be enforced. */
	bool bForceCaseSensitive = false;
	
	/** If input data should be normalized first. */
	bool bNormalizeInput = true;
};