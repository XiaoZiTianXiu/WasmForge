// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Internationalization/Text.h"
#include "UObject/NameTypes.h"

/** Container for an alias and its optional display name override */
struct FContentBrowserLocalizedAlias
{
	FName Alias;
	FText DisplayName;

	bool operator==(const FContentBrowserLocalizedAlias& Other) const
	{
		return Alias == Other.Alias;
	}

	bool operator!=(const FContentBrowserLocalizedAlias& Other) const
	{
		return Alias != Other.Alias;
	}

	friend uint32 GetTypeHash(const FContentBrowserLocalizedAlias& This)
	{
		return GetTypeHash(This.Alias);
	}
};
