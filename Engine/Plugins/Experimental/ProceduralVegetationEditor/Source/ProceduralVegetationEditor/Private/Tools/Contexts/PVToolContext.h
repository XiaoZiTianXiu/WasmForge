// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "Graph/PCGStackContext.h"

#include "PVToolContext.generated.h"

class UPVData;

/** PVE-specific context object stored alongside UPCGNodeToolContext in the context store.
 *  Carries vegetation data that PCG's generic context does not hold. */
UCLASS()
class UPVToolContextObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	FPCGStack InspectionStack;
};
