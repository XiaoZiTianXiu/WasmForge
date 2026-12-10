// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "WebAPICommon.generated.h"

USTRUCT(BlueprintType)
struct WEBAPIEDITOR_API FWebAPITemplateString
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category="String")
	FString String;

	FWebAPITemplateString() = default;

	explicit FWebAPITemplateString(FString&& InString)
		: String(MoveTemp(InString))
	{
	}

	FString PopulateTemplate(const FStringFormatNamedArguments& InArgs);

	/** Gets the validity of the template string. */
	bool IsValid();
	
	/** Gets the validity of the template string for the given named arguments. */
	bool IsValid(const FStringFormatNamedArguments& InArgs);
};
