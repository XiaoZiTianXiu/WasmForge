// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ISearchProvider.h"

class FAssetRegistrySearchProvider : public ISearchProvider
{
public:
	virtual ~FAssetRegistrySearchProvider() { }
	virtual void Search(FSearchQueryPtr SearchQuery) override;
};
