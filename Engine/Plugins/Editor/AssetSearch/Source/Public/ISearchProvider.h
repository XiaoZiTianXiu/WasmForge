// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SearchQuery.h"

class ISearchProvider
{
public:
	virtual ~ISearchProvider() { }
	virtual void Search(FSearchQueryPtr SearchQuery) = 0;
};
