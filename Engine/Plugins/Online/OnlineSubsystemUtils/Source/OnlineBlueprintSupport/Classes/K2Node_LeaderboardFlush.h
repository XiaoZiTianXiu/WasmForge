// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "K2Node_BaseAsyncTask.h"
#include "K2Node_LeaderboardFlush.generated.h"

#define UE_API ONLINEBLUEPRINTSUPPORT_API

UCLASS(MinimalAPI)
class UK2Node_LeaderboardFlush : public UK2Node_BaseAsyncTask
{
	GENERATED_UCLASS_BODY()

	//~ Begin UEdGraphNode Interface
	UE_API virtual FText GetTooltipText() const override;
	UE_API virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	//~ End UEdGraphNode Interface

	//~ Begin UK2Node Interface
	UE_API virtual FText GetMenuCategory() const override;
	//~ End UK2Node Interface
};

#undef UE_API
