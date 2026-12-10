// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "InteractiveTool.h"

#include "UVEditorMechanicAdapterTool.generated.h"

class UInteractiveToolManager;

/**
 * This is a dummy tool that only exists to make it possible for mechanics to be used in
 * outside of an actual tool. The tool can be passed in to the mechanics' Setup() calls. 
 * If necessary, the behaviors can be extracted via GetInputBehaviors() to be placed into 
 * an input router.
 */
UCLASS(MinimalAPI)
class UUVEditorMechanicAdapterTool : public UInteractiveTool
{
	GENERATED_BODY()

public:
	UInteractiveToolManager* ToolManager = nullptr;

	virtual UInteractiveToolManager* GetToolManager() const override { return ToolManager; }
};
