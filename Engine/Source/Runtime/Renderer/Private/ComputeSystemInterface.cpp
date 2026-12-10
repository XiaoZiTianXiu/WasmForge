// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ComputeSystemInterface.h"

namespace ComputeSystemInterface
{
	TArray<IComputeSystem*> GRegisteredSystems;

	void RegisterSystem(IComputeSystem* InSystem)
	{
		GRegisteredSystems.AddUnique(InSystem);
	}

	void UnregisterSystem(IComputeSystem* InSystem)
	{
		for (int32 SystemIndex = 0; SystemIndex < GRegisteredSystems.Num(); ++SystemIndex)
		{
			if (GRegisteredSystems[SystemIndex] == InSystem)
			{
				GRegisteredSystems.RemoveAtSwap(SystemIndex, EAllowShrinking::No);
				break;
			}
		}
	}

	void CreateWorkers(FSceneInterface const* InScene, TArray<IComputeTaskWorker*>& OutWorkders)
	{
		for (IComputeSystem* System : GRegisteredSystems)
		{
			System->CreateWorkers(InScene, OutWorkders);
		}
	}

	void DestroyWorkers(FSceneInterface const* InScene, TArray<IComputeTaskWorker*>& InOutWorkders)
	{
		for (IComputeSystem* System : GRegisteredSystems)
		{
			System->DestroyWorkers(InScene, InOutWorkders);
		}

		ensure(InOutWorkders.Num() == 0);
	}
}
