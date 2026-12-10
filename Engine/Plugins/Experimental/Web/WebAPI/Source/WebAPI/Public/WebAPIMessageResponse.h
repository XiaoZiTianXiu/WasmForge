// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "WebAPIMessageResponse.generated.h"

/**
 * 
 */
USTRUCT(BlueprintType)
struct WEBAPI_API FWebAPIMessageResponse
{
	GENERATED_BODY()

	virtual ~FWebAPIMessageResponse() = default;

	virtual const FText& GetMessage() const;
};

inline const FText& FWebAPIMessageResponse::GetMessage() const
{
	return FText::GetEmpty();
}
