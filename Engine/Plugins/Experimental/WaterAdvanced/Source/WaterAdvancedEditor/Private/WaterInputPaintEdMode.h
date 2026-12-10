// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Tools/UEdMode.h"
#include "WaterInputPaintEdMode.generated.h"

/**
 * Editor mode that hosts the shallow-water input-paint tool. Activated only from the ShallowWaterRiver
 * details panel ("Paint Inputs"); hidden from the global modes toolbar (FEditorModeInfo bIsVisible=false)
 * because the tool needs a selected ShallowWaterRiver. Forwards viewport input to the tool via the
 * UEdMode interactive-tools context (see UEdMode.h).
 */
UCLASS()
class UWaterInputPaintEdMode : public UEdMode
{
	GENERATED_BODY()

public:
	const static FEditorModeID EM_WaterInputPaintModeId;
	static FString PaintToolName;

	UWaterInputPaintEdMode();

	virtual void Enter() override;
	virtual void CreateToolkit() override;
	virtual TMap<FName, TArray<TSharedPtr<FUICommandInfo>>> GetModeCommands() const override;
};
