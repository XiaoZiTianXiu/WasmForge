// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataLinkOAuthTokenHandle.generated.h"

class UDataLinkOAuthSettings;

USTRUCT()
struct FDataLinkOAuthTokenHandle
{
	GENERATED_BODY()

	FDataLinkOAuthTokenHandle() = default;

	explicit FDataLinkOAuthTokenHandle(const UDataLinkOAuthSettings* InOAuthSettings);

	bool operator==(const FDataLinkOAuthTokenHandle& InOther) const;

	friend uint32 GetTypeHash(const FDataLinkOAuthTokenHandle& InHandle)
	{
		return InHandle.CachedHash;
	}

private:
	void RecalculateHash();

	UPROPERTY()
	uint32 CachedHash = 0;

	UPROPERTY()
	TObjectPtr<const UDataLinkOAuthSettings> OAuthSettings;
};
