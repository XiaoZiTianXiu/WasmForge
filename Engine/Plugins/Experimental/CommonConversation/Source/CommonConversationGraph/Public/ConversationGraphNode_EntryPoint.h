// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ConversationGraphNode.h"
#include "ConversationGraphNode_EntryPoint.generated.h"

#define UE_API COMMONCONVERSATIONGRAPH_API

/** Root node of this conversation block */
UCLASS(MinimalAPI)
class UConversationGraphNode_EntryPoint : public UConversationGraphNode
{
	GENERATED_UCLASS_BODY()

	UE_API virtual void AllocateDefaultPins() override;
	UE_API virtual FName GetNameIcon() const override;
};

#undef UE_API
