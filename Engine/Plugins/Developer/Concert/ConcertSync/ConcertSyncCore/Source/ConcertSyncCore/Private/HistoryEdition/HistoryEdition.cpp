// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HistoryEdition/HistoryEdition.h"

#include "ConcertLogGlobal.h"
#include "ConcertSyncSessionDatabase.h"
#include "HistoryEdition/HistoryAnalysis.h"

namespace UE::ConcertSyncCore
{
	TSet<FActivityID> CombineRequirements(const FHistoryAnalysisResult& ToDelete)
	{
		TSet<FActivityID> Result;
		for (const FActivityID ActivityID : ToDelete.HardDependencies)
		{
			Result.Add(ActivityID);
		}
		for (const FActivityID ActivityID : ToDelete.PossibleDependencies)
		{
			Result.Add(ActivityID);
		}
		return Result;
	}
}

