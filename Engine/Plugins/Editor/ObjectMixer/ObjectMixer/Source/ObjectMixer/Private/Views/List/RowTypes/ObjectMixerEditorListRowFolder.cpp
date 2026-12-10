// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Views/List/RowTypes/ObjectMixerEditorListRowFolder.h"

#include "Views/List/SObjectMixerEditorList.h"

const FSceneOutlinerTreeItemType FObjectMixerEditorListRowFolder::Type(&FFolderTreeItem::Type);

void FObjectMixerEditorListRowFolder::OnVisibilityChanged(const bool bNewVisibility)
{
	RowData.OnChangeVisibility(SharedThis(this), bNewVisibility);

	if (TSharedPtr<SObjectMixerEditorList> ListView = RowData.GetListView().Pin())
	{
		ListView->EvaluateAndSetEditorVisibilityPerRow();
	}
}
