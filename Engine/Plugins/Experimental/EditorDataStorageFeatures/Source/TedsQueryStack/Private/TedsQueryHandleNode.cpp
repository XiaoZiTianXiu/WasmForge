// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TedsQueryHandleNode.h"

namespace UE::Editor::DataStorage::QueryStack
{
	FQueryHandleNode::FQueryHandleNode(QueryHandle Query)
		: Query(Query)
	{
	}

	void FQueryHandleNode::SetQuery(QueryHandle InQuery)
	{
		Query = InQuery;
		Revision++;
	}

	INode::RevisionId FQueryHandleNode::GetRevision() const
	{
		return Revision;
	}

	void FQueryHandleNode::Update(FTimespan AllottedTime)
	{
		// Nothing to update.
	}

	void FQueryHandleNode::VisitParents(ParentListCallback Callback)
	{
		// No parents to visit.
	}

	QueryHandle FQueryHandleNode::GetQuery() const
	{
		return Query;
	}
} // namespace UE::Editor::DataStorage::QueryStack
