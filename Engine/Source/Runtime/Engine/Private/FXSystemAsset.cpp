// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FXSystemAsset.h"
#include "Materials/MaterialInterface.h"
#include "PSOPrecacheMaterial.h"

UFXSystemAsset::UFXSystemAsset(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UFXSystemAsset::LaunchPSOPrecachingInternal(const FMaterialInterfacePSOPrecacheParamsList& PSOPrecacheParamsList)
{
	FGraphEventArray PrecachePSOsEvents;
	if (IsComponentPSOPrecachingEnabled())
	{
		for (const FMaterialInterfacePSOPrecacheParams& MaterialPSOPrecacheParams : PSOPrecacheParamsList)
		{
			if (MaterialPSOPrecacheParams.MaterialInterface)
			{
				FGraphEventArray MaterialPSOsEvents = MaterialPSOPrecacheParams.MaterialInterface->PrecachePSOs(MaterialPSOPrecacheParams.VertexFactoryDataList, MaterialPSOPrecacheParams.PSOPrecacheParams, MaterialPSOPrecacheParams.Priority, MaterialPSOPrecacheRequestIDs);
				if (!MaterialPSOsEvents.IsEmpty())
				{
					MaterialPSORequests.Add(MaterialPSOPrecacheParams.MaterialInterface, MaterialPSOsEvents);
					PrecachePSOsEvents.Append(MaterialPSOsEvents);
				}
			}
		}
	}

	if (!PrecachePSOsEvents.IsEmpty())
	{
		struct FReleasePrecachePSOsEventTask
		{
			explicit FReleasePrecachePSOsEventTask(UFXSystemAsset* OwnerAsset)
				: WeakOwnerAsset(OwnerAsset)
			{
			}

			static TStatId GetStatId() { return TStatId(); }
			static ENamedThreads::Type GetDesiredThread() { return ENamedThreads::GameThread; }
			static ESubsequentsMode::Type GetSubsequentsMode() { return ESubsequentsMode::TrackSubsequents; }

			void DoTask(ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent)
			{
				if (UFXSystemAsset* Asset = WeakOwnerAsset.Get())
				{
					Asset->PrecachePSOsEvent = nullptr;
					Asset->MaterialPSORequests.Empty();
				}
			}

			TWeakObjectPtr<UFXSystemAsset> WeakOwnerAsset;
		};

		TGraphTask<FReleasePrecachePSOsEventTask>* ReleasePrecachePSOsEventTask = TGraphTask<FReleasePrecachePSOsEventTask>::CreateTask(&PrecachePSOsEvents).ConstructAndHold(this);
		PrecachePSOsEvent = ReleasePrecachePSOsEventTask->GetCompletionEvent();
		ReleasePrecachePSOsEventTask->Unlock();
	}

	PSOPrecachingLaunched = true;
}

bool UFXSystemAsset::IsLoadingPSOCache(UMaterialInterface* Material) const
{
	if (!PSOPrecachingLaunched || MaterialPSORequests.IsEmpty() || !MaterialPSORequests.Contains(Material))
	{
		return false;
	}
	for (const FGraphEventRef& Task : MaterialPSORequests[Material])
	{
		if (Task && !Task->IsCompleted())
		{
			return true;
		}
	}
	return false;
}
