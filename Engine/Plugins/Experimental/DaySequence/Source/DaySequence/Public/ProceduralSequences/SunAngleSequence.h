// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ProceduralDaySequence.h"

#include "SunAngleSequence.generated.h"

#define UE_API DAYSEQUENCE_API

/**
 * A procedural sequence that linearly animates the sun.
 */
USTRUCT()
struct FSunAngleSequence : public FProceduralDaySequence
{
	GENERATED_BODY()

	virtual ~FSunAngleSequence() override = default;

	UPROPERTY(EditAnywhere, Category = "Procedural Parameters")
	FName SunComponentName = FName(TEXT("Sun"));

private:
	
	UE_API virtual void BuildSequence(UProceduralDaySequenceBuilder* InBuilder) override;
};

#undef UE_API
