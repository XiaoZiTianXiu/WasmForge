// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "DetailsViewObjectFilter.h"

class UObject;

/**
 * The default object set is just a pass through to the details panel.  
 */
class FDetailsViewDefaultObjectFilter : public FDetailsViewObjectFilter
{
public:
	FDetailsViewDefaultObjectFilter(bool bInAllowMultipleRoots);

	/**
	 * FDetailsViewObjectFilter interface
	 */
	virtual TArray<FDetailsViewObjectRoot> FilterObjects(const TArray<UObject*>& SourceObjects);

private:
	bool bAllowMultipleRoots;
};