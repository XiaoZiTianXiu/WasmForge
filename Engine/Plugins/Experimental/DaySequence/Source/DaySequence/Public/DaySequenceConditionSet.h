// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Templates/SubclassOf.h"

#include "DaySequenceConditionSet.generated.h"

class UDaySequenceConditionTag;

USTRUCT()
struct FDaySequenceConditionSet
{
	GENERATED_BODY()
	
	/**
	 * TMap where the key specifies a condition tag and the value specifies the
	 * expected value for that condition when evaluating this condition set.
	 * 
	 * Note: This type needs to be specified explicitly for Conditions because we can't use a typedef for a UPROPERTY.
	 */
	typedef TMap<TSubclassOf<UDaySequenceConditionTag>, bool> FConditionValueMap;
	
	UPROPERTY(EditAnywhere, Category = "Conditions")
	TMap<TSubclassOf<UDaySequenceConditionTag>, bool> Conditions;
};