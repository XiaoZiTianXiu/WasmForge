// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AIGraph.h"
#include "ConversationGraph.generated.h"

#define UE_API COMMONCONVERSATIONGRAPH_API

class UConversationDatabase;

UCLASS(MinimalAPI)
class UConversationGraph : public UAIGraph
{
	GENERATED_UCLASS_BODY()

public:
	// UAIGraph interface
	UE_API virtual void UpdateAsset(int32 UpdateFlags) override;
	// End of UAIGraph interface
};

#undef UE_API
