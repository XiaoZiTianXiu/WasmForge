// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WorkspaceNavigation.h"
#include "UAFVariableNavigationRequest.generated.h"

// Navigation payload for a variable: the entry to select in the Variables outliner.
USTRUCT()
struct FUAFVariableNavigationRequest : public FWorkspaceNavigationRequest
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid EntryGuid;

	UPROPERTY()
	FName VariableName;
};
