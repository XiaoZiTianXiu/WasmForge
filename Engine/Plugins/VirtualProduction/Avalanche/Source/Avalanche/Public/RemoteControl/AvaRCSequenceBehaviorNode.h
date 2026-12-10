// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaSequenceName.h"
#include "AvaSequenceShared.h"
#include "Behaviour/RCBehaviourNode.h"
#include "AvaRCSequenceBehaviorNode.generated.h"

/** Performs an action (e.g. Play, Stop) for a defined Motion Design sequence */
UCLASS(MinimalAPI)
class UAvaRCSequenceBehaviorNode : public URCBehaviourNode
{
	GENERATED_BODY()

public:
	UAvaRCSequenceBehaviorNode();

protected:
	//~ Begin URCBehaviourNode
	bool Execute(URCBehaviour* InBehavior) const override;
	bool IsSupported(URCBehaviour* InBehavior) const override;
	void OnPassed(URCBehaviour* InBehavior) const;
	UClass* GetBehaviourClass() const override;
	//~ End URCBehaviourNode

private:
	/** Sequence name to play */
	UPROPERTY(EditAnywhere, Category="Sequence")
	FAvaSequenceName SequenceName;

	/** Action to perform for the given sequence */
	UPROPERTY(EditAnywhere, Category="Sequence")
	EAvaSequenceActionType SequenceAction = EAvaSequenceActionType::Play;

	/** Sequence Play Settings */
	UPROPERTY(EditAnywhere, Category="Sequence", meta=(EditCondition="SequenceAction==EAvaSequenceActionType::Play", EditConditionHides))
	FAvaSequencePlayParams PlaySettings;
};
