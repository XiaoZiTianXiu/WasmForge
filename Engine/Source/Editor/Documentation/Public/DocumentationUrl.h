// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

#include "DocumentationUrl.generated.h"

USTRUCT()
struct FDocumentationUrl
{
	GENERATED_BODY()

	FDocumentationUrl() = default;
	explicit FDocumentationUrl(const FString& Link) : Link(Link) {}
	FDocumentationUrl(const FString& Link, const FString& BaseUrlId) : Link(Link), BaseUrlId(BaseUrlId) {}

	/** Link for documentation page (page id, full url) */
	UPROPERTY()
	FString Link;

	UPROPERTY()
	FString BaseUrlId;

	bool IsValid() const { return !Link.IsEmpty() || !BaseUrlId.IsEmpty(); }

	FString ToString() const { return !BaseUrlId.IsEmpty() ? (BaseUrlId + ":" + Link) : Link; }
};
