// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaOutlinerDefines.h"
#include "Containers/ContainersFwd.h"

namespace UE::AvaOutliner
{
	/**
	 * Compares the absolute order of the items in the Outliner and returns true if A comes before B in the outliner.
	 * Useful to use when sorting Items.
	 */
	AVALANCHEOUTLINER_API bool CompareOutlinerItemOrder(const FAvaOutlinerItemPtr& A, const FAvaOutlinerItemPtr& B);

	/** Returns two subset arrays of Items: one is containing only Sortable Items and the other Non Sortable Items */
	AVALANCHEOUTLINER_API void SplitItems(const TArray<FAvaOutlinerItemPtr>& InItems
		, TArray<FAvaOutlinerItemPtr>& OutSortable
		, TArray<FAvaOutlinerItemPtr>& OutUnsortable);
}
