// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "StructUtils/InstancedStruct.h"

#include "UAFInstancedAnimOpList.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	struct FUAFAnimOp;

	USTRUCT()
	struct FUAFInstancedAnimOpList
	{
		GENERATED_BODY()

		FUAFInstancedAnimOpList() = default;
		UE_API FUAFInstancedAnimOpList(const TArray<FUAFAnimOp*>& AnimOps);

		UPROPERTY(EditAnywhere, Category = "AnimOps", meta = (ExpandByDefault))
		TArray<FInstancedStruct> AnimOps;
	};
}

#undef UE_API
