// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Types/TargetingSystemDataStores.h"

namespace UE
{
	namespace TargetingSystem
	{
		/** Data Stores used for Targeting Requests */
		TTargetingDataStore<FTargetingRequestData> GTargetingRequestDataStore;
		TTargetingDataStore<const FTargetingTaskSet*> GTargetingTaskSetDataStore;
		TTargetingDataStore<FTargetingSourceContext> GTargetingSourceDataStore;
		TTargetingDataStore<FTargetingDefaultResultsSet> GTargetingResultsDataStore;
		TTargetingDataStore<FTargetingAsyncTaskData> GTargetingAsyncTaskDataStore;
		TTargetingDataStore<FTargetingImmediateTaskData> GTargetingImmediateTaskDataStore;

#if ENABLE_DRAW_DEBUG

		TTargetingDataStore<FTargetingDebugData> GTargetingDebugDataStore;

#endif // ENABLE_DRAW_DEBUG

	} // TargetingSystem
} // UE