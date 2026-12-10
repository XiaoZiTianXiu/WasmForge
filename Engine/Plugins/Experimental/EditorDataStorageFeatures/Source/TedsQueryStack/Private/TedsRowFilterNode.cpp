// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TedsRowFilterNode.h"

namespace UE::Editor::DataStorage::QueryStack
{
	FRowHandleArrayView FRowFilterNode::GetRows() const
	{
		return Rows.GetRows();
	}

	FRowHandleArray& FRowFilterNode::GetMutableRows()
	{
		return Rows;
	}

	IRowNode::RevisionId FRowFilterNode::GetRevision() const
	{
		return Revision;
	}

	void FRowFilterNode::Update(FTimespan AllottedTime)
	{
		if (CachedParentRevisionID != ParentRowNode->GetRevision())
		{
			Rows.Reset();
			Storage->FilterRowsBy(Rows, ParentRowNode->GetRows(), Options, Filter);

			++Revision;
			CachedParentRevisionID = ParentRowNode->GetRevision();
		}
	}

	void FRowFilterNode::VisitParents(ParentListCallback Callback)
	{
		Callback(ParentRowNode);
	}

	void FRowFilterNode::ForceRefresh()
	{
		CachedParentRevisionID = TNumericLimits<RevisionId>::Max();
	}
} // namespace UE::Editor::DataStorage::QueryStack
