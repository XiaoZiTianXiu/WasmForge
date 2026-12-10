// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "K2Node_ExternalGraphInterface.generated.h"

class UEdGraph;

UINTERFACE(MinimalAPI, meta=(CannotImplementInterfaceInBlueprint))
class UK2Node_ExternalGraphInterface : public UInterface
{
	GENERATED_BODY()
};

class IK2Node_ExternalGraphInterface
{
	GENERATED_BODY()

public:
	// Get external graphs to display for this node
	virtual TArray<UEdGraph*> GetExternalGraphs() const = 0;
};
