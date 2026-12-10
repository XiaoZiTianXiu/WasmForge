// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "UObject/Object.h"
#include "UObject/ObjectPtr.h"

#include "AIAssistantAgentUndoTestObjects.generated.h"

// Object with a representative property mix (value, string, container, object
// reference) for exercising agent undo record capture and restore.
UCLASS()
class UAIAssistantAgentUndoTestObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	int32 IntValue = 0;

	UPROPERTY()
	FString StringValue;

	UPROPERTY()
	TArray<int32> IntArray;

	UPROPERTY()
	TObjectPtr<UObject> ObjectRef;
};

// Stand-in for the layout of UAIAssistantAgentUndoTestObject after a class
// edit: IntValue is unchanged, StringValue was renamed, IntArray was retyped,
// ObjectRef was removed, and bBoolValue was added. Only IntValue should match
// a UAIAssistantAgentUndoTestObject pre-state by name during a tagged restore.
UCLASS()
class UAIAssistantAgentUndoTestReinstancedObject : public UObject
{
	GENERATED_BODY()

public:
	/** Unchanged: same name and type as UAIAssistantAgentUndoTestObject::IntValue. */
	UPROPERTY()
	int32 IntValue = 0;

	/** Renamed from StringValue. */
	UPROPERTY()
	FString RenamedStringValue;

	/** Retyped: was TArray<int32> in the original layout. */
	UPROPERTY()
	int32 IntArray = 0;

	/** Added: has no counterpart in the original layout. */
	UPROPERTY()
	bool bBoolValue = false;
};
