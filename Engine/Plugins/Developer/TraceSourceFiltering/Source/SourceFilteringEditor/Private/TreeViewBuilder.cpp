// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TreeViewBuilder.h"
#include "IFilterObject.h"

void FTreeViewDataBuilder::AddFilterObject(TSharedRef<IFilterObject> FilterObject)
{	
	FilterObjects.Add(FilterObject);
	FlatFilterObjects.Add(FilterObject);
}

void FTreeViewDataBuilder::AddChildFilterObject(TArray<TSharedPtr<IFilterObject>> InFilterObjects, TSharedRef<IFilterObject> ParentObject)
{
	for (TSharedPtr<IFilterObject> ChildFilter: InFilterObjects)
	{
		FlatFilterObjects.Add(ChildFilter);
	}

	ParentToChildren.FindOrAdd(ParentObject).Append(InFilterObjects);
}
