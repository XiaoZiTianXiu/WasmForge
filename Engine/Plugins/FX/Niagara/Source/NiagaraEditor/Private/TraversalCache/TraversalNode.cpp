// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TraversalCache/TraversalNode.h"

namespace UE::Niagara::TraversalCache
{

const FSelectInputData* FSelectData::FindInputDataForSelectValue(const FSelectValue& SelectValue) const
{
	for (const FSelectInputData& SelectInputData : InputData)
	{
		if (SelectInputData.SelectValue == SelectValue)
		{
			return &SelectInputData;
		}
	}
	return nullptr;
}

const FSelectInputData* FSelectData::FindInputDataForConnectionPinId(const FGuid& ConnectionPinId) const
{
	for (const FSelectInputData& SelectInputData : InputData)
	{
		if (SelectInputData.ConnectionPinId.IsSet() && SelectInputData.ConnectionPinId.GetValue() == ConnectionPinId)
		{
			return &SelectInputData;
		}
	}
	return nullptr;
}

const FTraversalNode* FTraversalNode::GetConnectedNodeByPinId(const FGuid& PinId) const
{
	const FConnection* MatchingConnection = Connections.FindByPredicate([PinId](const FConnection& Connection) { return Connection.PinId == PinId; });
	return MatchingConnection != nullptr ? &MatchingConnection->GetNode() : nullptr;
}

} // UE::Niagara::TraversalCache