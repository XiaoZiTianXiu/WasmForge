// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAFVariableDragDropContext.generated.h"

class UEdGraph;

UCLASS()
class UUAFVariableDragDropContext : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TObjectPtr<UEdGraph> ParentGraph;

	FVector2f Location;
	FName Name;
	FString TypeObjectPath;
	FString SourceObjectPath;
	FString TypeName;
};