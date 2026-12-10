// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TedsRowHandleSortNode.h"

namespace UE::Editor::DataStorage::QueryStack
{
	FRowHandleSortNode::FRowHandleSortNode(TSharedPtr<IRowNode> InParent)
		: Parent(MoveTemp(InParent))
	{
		FRowHandleArray& ParentRows = Parent->GetMutableRows();
		ParentRows.Sort();
		ParentRevision = Parent->GetRevision();
	}

	INode::RevisionId FRowHandleSortNode::GetRevision() const
	{
		return ParentRevision;
	}

	void FRowHandleSortNode::Update(FTimespan AllottedTime)
	{
		if (Parent->GetRevision() != ParentRevision)
		{
			Parent->GetMutableRows().Sort();
			ParentRevision = Parent->GetRevision();
		}
	}

	void FRowHandleSortNode::VisitParents(ParentListCallback Callback)
	{
		Callback(Parent);
	}

	FRowHandleArrayView FRowHandleSortNode::GetRows() const
	{
		return Parent->GetRows();
	}

	FRowHandleArray& FRowHandleSortNode::GetMutableRows()
	{
		return Parent->GetMutableRows();
	}
} // namespace UE::Editor::DataStorage::QueryStack
