// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PoseSearch/PoseHistoryProvider.h"
#include "PoseSearch/AnimNode_PoseSearchHistoryCollector.h"

namespace UE::PoseSearch
{
	
const IPoseHistory& FPoseHistoryProvider::GetPoseHistory() const
{
	check(HistoryCollector);
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	return HistoryCollector->GetPoseHistory();
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
}

const IPoseHistory* FPoseHistoryProvider::GetPoseHistoryPtr() const
{
	check(HistoryCollector);
	return HistoryCollector->GetPoseHistoryPtr();
}

} // namespace UE::PoseSearch