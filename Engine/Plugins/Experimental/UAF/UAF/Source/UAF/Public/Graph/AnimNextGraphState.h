// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "StructUtils/PropertyBag.h"
#include "AnimNextGraphState.generated.h"

// Default state for a graph entry point
USTRUCT()
struct FAnimNextGraphState
{
	GENERATED_BODY()

#if WITH_EDITORONLY_DATA
	void Reset()
	{
		State.Reset();
		PublicParameterStartIndex = INDEX_NONE;
	}
#endif

	// All state, both public and private
	UPROPERTY()
	FInstancedPropertyBag State;

	// Index of the first public parameter, of INDEX_NONE if no public parameter is present
	UPROPERTY()
	int32 PublicParameterStartIndex = INDEX_NONE;
};