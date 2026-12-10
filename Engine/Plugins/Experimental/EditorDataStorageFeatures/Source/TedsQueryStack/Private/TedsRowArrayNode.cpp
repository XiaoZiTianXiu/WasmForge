// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TedsRowArrayNode.h"

namespace UE::Editor::DataStorage::QueryStack
{
	FRowArrayNode::FRowArrayNode(FRowHandleArray Rows)
		: Rows(MoveTemp(Rows))
	{
	}

	void FRowArrayNode::MarkDirty()
	{
		Revision++;
	}

	INode::RevisionId FRowArrayNode::GetRevision() const
	{
		return Revision;
	}

	void FRowArrayNode::Update(FTimespan AllottedTime)
	{
	}

	void FRowArrayNode::VisitParents(ParentListCallback Callback)
	{
	}

	FRowHandleArrayView FRowArrayNode::GetRows() const
	{
		return Rows.GetRows();
	}

	FRowHandleArray& FRowArrayNode::GetMutableRows()
	{
		return Rows;
	}
} // namespace UE::Editor::DataStorage::QueryStack
