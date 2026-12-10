// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MLAdapterTypes.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"

DEFINE_LOG_CATEGORY(LogMLAdapter);

namespace FMLAdapter
{
	AController* ActorToController(AActor& Actor)
	{
		AController* AsController = Cast<AController>(&Actor);
		if (AsController == nullptr)
		{
			APawn* AsPawn = Cast<APawn>(&Actor);
			AsController = AsPawn ? AsPawn->GetController() : nullptr;
		}
		return AsController;
	}
}
