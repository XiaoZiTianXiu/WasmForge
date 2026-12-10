// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Replication/Editor/View/IReplicationStreamViewer.h"

namespace UE::ConcertSharedSlate
{
	TArray<FSoftObjectPath> IReplicationStreamViewer::GetObjectsBeingPropertyEdited() const
	{
		TArray<FSoftObjectPath> Result;
		Algo::Transform(GetSelectedObjects(), Result, [](const TSoftObjectPtr<>& Object){ return Object.GetUniqueID(); });
		return Result;
	}
}
