// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanPipelineSlotSelection.h"

FMetaHumanPipelineSlotSelection::FMetaHumanPipelineSlotSelection(FName InSlotName, const FMetaHumanPaletteItemKey& InSelectedItem)
	: SlotName(InSlotName)
	, SelectedItem(InSelectedItem)
{
}

FMetaHumanPipelineSlotSelection::FMetaHumanPipelineSlotSelection(const FMetaHumanPaletteItemPath& InParentItemPath, FName InSlotName, const FMetaHumanPaletteItemKey& InSelectedItem)
	: ParentItemPath(InParentItemPath)
	, SlotName(InSlotName)
	, SelectedItem(InSelectedItem)
{
}

bool operator<(const FMetaHumanPipelineSlotSelection& A, const FMetaHumanPipelineSlotSelection& B)
{
	const int32 ParentPathComparison = A.ParentItemPath.Compare(B.ParentItemPath);

	if (ParentPathComparison != 0)
	{
		return ParentPathComparison < 0;
	}

	if (A.SelectedItem < B.SelectedItem)
	{
		return true;
	}

	return A.SelectedItem == B.SelectedItem
		&& A.SlotName.CompareIndexes(B.SlotName) < 0;
}

FMetaHumanPaletteItemPath FMetaHumanPipelineSlotSelection::GetSelectedItemPath() const
{
	return FMetaHumanPaletteItemPath(ParentItemPath, SelectedItem);
}
