// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNextAssetWorkspaceAssetUserData.h"
#include "WorkspaceAssetRegistryInfo.h"
#include "Engine/AssetUserData.h"
#include "StateTreeTypes.h"
#include "Styling/SlateColor.h"

#include "AnimNextStateTreeWorkspaceExports.generated.h"

USTRUCT()
struct FAnimNextStateTreeOutlinerData : public FAnimNextRigVMAssetOutlinerData
{
	GENERATED_BODY()
	
	FAnimNextStateTreeOutlinerData() = default;
};

USTRUCT()
struct FAnimNextStateTreeStateOutlinerData : public FWorkspaceOutlinerItemData
{
	GENERATED_BODY()
	
	FAnimNextStateTreeStateOutlinerData() = default;

	UPROPERTY()
	FName StateName = NAME_None;

	UPROPERTY()
	FGuid StateId;

	UPROPERTY()
	bool bIsLeafState = true;

	UPROPERTY()
	EStateTreeStateSelectionBehavior SelectionBehavior = EStateTreeStateSelectionBehavior::None;

	UPROPERTY()
	EStateTreeStateType Type = EStateTreeStateType::State;

	UPROPERTY()
	FSlateColor Color;
};
