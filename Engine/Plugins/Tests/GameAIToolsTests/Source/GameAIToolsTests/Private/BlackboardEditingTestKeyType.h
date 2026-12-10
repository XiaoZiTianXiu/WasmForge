// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BehaviorTree/Blackboard/BlackboardKeyType.h"
#include "Math/IntPoint.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/UnrealType.h"

#include "BlackboardEditingTestKeyType.generated.h"

/** A struct with references in a fixed-size array, for the asset reference filter's per-element checks of a Struct key default. */
USTRUCT()
struct FBlackboardEditingTestReferences
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Blackboard)
	TObjectPtr<UObject> References[2];
};

/**
 * A key type shaped like a plugin's: a struct default no typed setter covers, a setting its PostEditChangeProperty normalises, a
 * setting with its own setter, derived state, references in a fixed-size array, and an instanced struct setting.
 * Hidden from the key type picker, so tests add it through the blackboard's raw Keys.
 */
UCLASS(EditInlineNew, HideDropDown)
class UBlackboardEditingTestKeyType : public UBlackboardKeyType
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, Category = Blackboard)
	FIntPoint DefaultValue = FIntPoint::ZeroValue;

	/** Truncated toward zero to a multiple of 10 by PostEditChangeProperty. */
	UPROPERTY(EditDefaultsOnly, Category = Blackboard)
	int32 Step = 0;

	UPROPERTY(EditDefaultsOnly, Category = Blackboard, meta = (ScriptNoExport))
	int32 GuardedSetting = 0;

	UPROPERTY(Transient)
	int32 DerivedState = 0;

	UPROPERTY(EditDefaultsOnly, Category = Blackboard)
	TObjectPtr<UObject> References[2];

	UPROPERTY(EditDefaultsOnly, Category = Blackboard)
	FInstancedStruct Payload;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override
	{
		Super::PostEditChangeProperty(PropertyChangedEvent);
		if (PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(UBlackboardEditingTestKeyType, Step))
		{
			Step -= Step % 10;
		}
	}
#endif // WITH_EDITOR
};
