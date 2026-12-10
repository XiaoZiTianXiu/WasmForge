// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Module/AnimNextModuleContextData.h"
#include "Graph/AnimNextGraphInstance.h"
#include "AnimNextGraphContextData.generated.h"

namespace UE::UAF
{
	struct FLatentPropertyHandle;
}

// Currently unused; preserved as a typed graph-instance view for future callers.
USTRUCT()
struct FAnimNextGraphContextData : public FUAFAssetContextData
{
	GENERATED_BODY()

	FAnimNextGraphContextData() = default;

	FAnimNextGraphContextData(FAnimNextGraphInstance& InInstance, FName InEventName, float InDeltaTime)
		: FUAFAssetContextData(InInstance, InEventName, InDeltaTime)
	{
	}

	const FAnimNextGraphInstance& GetGraphInstance() const { return static_cast<const FAnimNextGraphInstance&>(GetInstance()); }

private:
	friend struct FAnimNextGraphInstance;
	friend struct FAnimNextExecuteContext;
};
