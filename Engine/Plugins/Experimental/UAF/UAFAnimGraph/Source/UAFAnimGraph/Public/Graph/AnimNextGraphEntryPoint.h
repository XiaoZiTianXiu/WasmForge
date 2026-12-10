// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Graph/AnimNextGraphState.h"
#include "TraitCore/EntryPointHandle.h"
#include "AnimNextGraphEntryPoint.generated.h"

USTRUCT()
struct FAnimNextGraphEntryPoint
{
	GENERATED_BODY()

	// The name of the entry point
	UPROPERTY()
	FName EntryPointName;

	// This is a handle to the root trait for a graph
	UPROPERTY()
	FAnimNextEntryPointHandle RootTraitHandle;
};

