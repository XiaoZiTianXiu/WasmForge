// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Behaviour/RCBehaviourNode.h"
#include "SceneStateEventTemplate.h"
#include "AvaSceneStateRCEventBehaviorNode.generated.h"

UCLASS(MinimalAPI)
class UAvaSceneStateRCEventBehaviorNode : public URCBehaviourNode
{
	GENERATED_BODY()

public:
	UAvaSceneStateRCEventBehaviorNode();

protected:
	//~ Begin URCBehaviourNode
	bool Execute(URCBehaviour* InBehavior) const override;
	bool IsSupported(URCBehaviour* InBehavior) const override;
	void OnPassed(URCBehaviour* InBehavior) const;
	UClass* GetBehaviourClass() const override;
	//~ End URCBehaviourNode

private:
	UPROPERTY(EditAnywhere, Category="Scene State")
	FSceneStateEventTemplate Event;
};
