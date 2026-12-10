// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Rig/IKRigDataTypes.h"
#include "UObject/Interface.h"

#include "IKRigInterface.generated.h"

UINTERFACE(MinimalAPI, Blueprintable)
class UIKGoalCreatorInterface : public UInterface
{
	GENERATED_BODY()
};

class IIKGoalCreatorInterface
{    
	GENERATED_BODY()

public:
	
	/** Add your own goals to the OutGoals map (careful not to remove existing goals in the map!)*/
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category=IKRigGoals)
    void AddIKGoals(TMap<FName, FIKRigGoal>& OutGoals);
};
