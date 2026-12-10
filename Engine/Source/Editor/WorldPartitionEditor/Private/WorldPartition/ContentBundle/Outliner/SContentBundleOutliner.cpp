// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldPartition/ContentBundle/Outliner/SContentBundleOutliner.h"

#include "WorldPartition/ContentBundle/ContentBundleEditor.h"

void SContentBundleOutliner::SelectContentBundle(const TWeakPtr<FContentBundleEditor>& ContentBundle)
{
	TSharedPtr<FContentBundleEditor> ContentBundleEditorPin = ContentBundle.Pin();
	if (ContentBundleEditorPin != nullptr)
	{
		FSceneOutlinerTreeItemPtr Item = GetTreeItem(FSceneOutlinerTreeItemID(ContentBundleEditorPin->GetTreeItemID()));
		if (Item->IsValid())
		{
			SetItemSelection(Item, true, ESelectInfo::Direct);
		}
	}	
}