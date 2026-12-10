// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BehaviorTreeGraphNode_Task.h"
#include "Containers/UnrealString.h"
#include "CoreMinimal.h"
#include "HAL/Platform.h"
#include "UObject/ObjectMacros.h"
#include "UObject/UObjectGlobals.h"

#include "BehaviorTreeGraphNode_SubtreeTask.generated.h"

class UObject;

UCLASS(MinimalAPI)
class UBehaviorTreeGraphNode_SubtreeTask : public UBehaviorTreeGraphNode_Task
{
	GENERATED_UCLASS_BODY()

	/** ModCounter of the subtree graph the injected nodes were copied from */
	UPROPERTY(Transient)
	int32 SubtreeVersion;

	/** name of the behavior tree asset the injected nodes were copied from */
	UPROPERTY(Transient)
	FString SubtreePath;

	/** updates nodes injected from subtree's root */
	bool UpdateInjectedNodes();

	virtual FLinearColor GetBackgroundColor(bool bIsActiveForDebugger) const override;
};
