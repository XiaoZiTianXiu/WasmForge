// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Behaviour/RCBehaviourNode.h"
#include "RCBehaviourOnValueChangedNode.generated.h"

/**
 * On Value Changed Behaviour Node
 *
 * This behaviour always returns true and thus executes all actions any time the Controller value is modified
 */
UCLASS()
class REMOTECONTROLLOGIC_API URCBehaviourOnValueChangedNode : public URCBehaviourNode
{
	GENERATED_BODY()

public:

	URCBehaviourOnValueChangedNode();

	//~ Begin URCBehaviourNode interface
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Remote Control Behaviour")
	bool Execute(URCBehaviour* InBehaviour) const override;

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Remote Control Behaviour")
	bool IsSupported(URCBehaviour* InBehaviour) const override;
	//~ End URCBehaviourNode interface
};
