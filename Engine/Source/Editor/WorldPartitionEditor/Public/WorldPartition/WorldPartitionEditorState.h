// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorState/WorldEditorState.h"
#include "WorldPartitionEditorState.generated.h"

UCLASS(MinimalAPI)
class UWorldPartitionEditorState : public UWorldDependantEditorState
{
	GENERATED_UCLASS_BODY()

	//~ Begin UEditorState Interface
	virtual FText GetCategoryText() const override;
private:
	virtual FOperationResult CaptureState() override;
	virtual FOperationResult RestoreState() const override;
	//~ End UEditorState Interface

private:
	UPROPERTY(EditAnywhere, Category = WorldState)
	TArray<FBox> LoadedEditorRegions;

	UPROPERTY(EditAnywhere, Category = WorldState)
	TArray<FName> LoadedEditorLocationVolumes;
};
