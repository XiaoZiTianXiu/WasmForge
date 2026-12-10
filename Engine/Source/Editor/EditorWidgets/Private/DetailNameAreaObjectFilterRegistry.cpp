// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DetailNameAreaObjectFilterRegistry.h"

#define LOCTEXT_NAMESPACE "EditorWidgets"

namespace UE::EditorWidgets
{

void FDetailNameAreaObjectFilterRegistry::RegisterDetailNameAreaObjectFilter(TUniquePtr<IDetailNameAreaObjectFilter>&& NewNameAreaFilter)
{
	const FName FilterName = NewNameAreaFilter->GetFilterName();
	ObjectFilters.Add({ FilterName, MoveTemp(NewNameAreaFilter) });
}

void FDetailNameAreaObjectFilterRegistry::UnregisterDetailNameAreaObjectFilter(const FName& FilterName)
{
	ObjectFilters.Remove(FilterName);
}

void FDetailNameAreaObjectFilterRegistry::ApplyAllFiltersToSelectedObjects(TArray<TWeakObjectPtr<UObject>>& InOutObjects) const
{
	for (const TPair<FName, TUniquePtr<IDetailNameAreaObjectFilter>>& Filter : ObjectFilters)
	{
		Filter.Value->FilterSelectedObjectsForNameArea(InOutObjects);
	}
}

} // end namespace UE::EditorWidgets

#undef LOCTEXT_NAMESPACE
