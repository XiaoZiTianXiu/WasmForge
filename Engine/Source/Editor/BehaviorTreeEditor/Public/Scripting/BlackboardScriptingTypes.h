// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Templates/SubclassOf.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ObjectPtr.h"

#include "BlackboardScriptingTypes.generated.h"

class UBlackboardData;
class UBlackboardKeyType;

/** A blackboard key as script reads it: the entry's settings and the blackboard in the parent chain that declares it. */
USTRUCT()
struct FBlackboardKeyInfo
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	FName Name;

	/** Class of the key's type object; null for a key without a type. */
	UPROPERTY(meta = (PythonReadOnly))
	TSubclassOf<UBlackboardKeyType> KeyType;

	/** Whether the key's value is synchronized across all instances of the blackboard. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bInstanceSynced = false;

	UPROPERTY(meta = (PythonReadOnly))
	FString Description;

	UPROPERTY(meta = (PythonReadOnly))
	FName Category;

	/** The blackboard that declares the key: the queried one, or the parent it is inherited from. */
	UPROPERTY(meta = (PythonReadOnly))
	TObjectPtr<UBlackboardData> Owner;
};
