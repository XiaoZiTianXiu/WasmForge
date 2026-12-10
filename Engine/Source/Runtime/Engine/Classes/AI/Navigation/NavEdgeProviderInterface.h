// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/ObjectMacros.h"
#include "UObject/Interface.h"
#include "NavEdgeProviderInterface.generated.h"

struct FNavEdgeSegment
{
	FVector P0, P1;
};

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UNavEdgeProviderInterface : public UInterface
{
	GENERATED_UINTERFACE_BODY()
};

class INavEdgeProviderInterface
{
	GENERATED_IINTERFACE_BODY()

	virtual bool GetEdges(const FVector& Center, float Range, TArray<FNavEdgeSegment>& Edges)
	{
		return false;
	}
};
