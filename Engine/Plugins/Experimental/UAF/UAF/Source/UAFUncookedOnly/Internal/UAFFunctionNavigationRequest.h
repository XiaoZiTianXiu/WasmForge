// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WorkspaceNavigation.h"
#include "UAFFunctionNavigationRequest.generated.h"

// Navigation payload for a function: the node to open and select in the Functions outliner.
USTRUCT()
struct FUAFFunctionNavigationRequest : public FWorkspaceNavigationRequest
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid EntryGuid;

	UPROPERTY()
	FName FunctionName;
};
