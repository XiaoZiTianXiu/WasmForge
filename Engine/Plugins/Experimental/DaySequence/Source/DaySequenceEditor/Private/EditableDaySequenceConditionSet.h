// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DaySequenceConditionSet.h"

#include "EditableDaySequenceConditionSet.generated.h"

UCLASS(Transient, MinimalAPI) 
class UEditableDaySequenceConditionSet : public UObject
{
public:
	GENERATED_BODY()

	UEditableDaySequenceConditionSet();
	
	void SetConditions(const FDaySequenceConditionSet::FConditionValueMap& InConditions);
	FDaySequenceConditionSet::FConditionValueMap& GetConditions();
	
	FString GetConditionSetExportText();

private:
	UPROPERTY()
	FDaySequenceConditionSet ConditionSet;
	
	FProperty* ConditionsProperty;
	FString ConditionsPropertyAsString;
};