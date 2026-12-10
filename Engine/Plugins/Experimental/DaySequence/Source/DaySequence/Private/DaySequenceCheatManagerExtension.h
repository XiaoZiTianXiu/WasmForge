// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameFramework/CheatManager.h"

#include "DaySequenceCheatManagerExtension.generated.h"

class ADaySequenceActor;

/** Cheats related to DaySequence */
UCLASS(NotBlueprintable)
class UDaySequenceCheatManagerExtension final : public UCheatManagerExtension
{
	GENERATED_BODY()

public:
	UDaySequenceCheatManagerExtension();

	UFUNCTION(Exec)
	void SetTimeOfDay(float NewTimeOfDay) const;

	UFUNCTION(Exec)
	void SetTimeOfDaySpeed(float NewTimeOfDaySpeedMultiplier) const;

private:
	ADaySequenceActor* GetDaySequenceActor() const;
};