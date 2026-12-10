// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
 
#include "Helpers/OnlineHelpers.h"

#include "Async/TaskGraphInterfaces.h"
#include "Containers/Ticker.h"

namespace UE::TestCommon {

void Tick()
{
	double TickTime = FTimespan::FromMilliseconds(TickFrequencyMs).GetTotalSeconds();
	FTSTicker::GetCoreTicker().Tick(TickTime);
	FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
}

/* UE::TestCommon */ }