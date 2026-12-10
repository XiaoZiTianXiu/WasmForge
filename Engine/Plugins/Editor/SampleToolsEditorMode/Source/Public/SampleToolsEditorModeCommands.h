// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/Commands.h"

class FSampleToolsEditorModeCommands : public TCommands<FSampleToolsEditorModeCommands>
{
public:
	FSampleToolsEditorModeCommands();

	virtual void RegisterCommands() override;
	static TMap<FName, TArray<TSharedPtr<FUICommandInfo>>> GetCommands();

	TSharedPtr<FUICommandInfo> CreateActorTool;
	TSharedPtr<FUICommandInfo> DrawCurveOnMeshTool;
	TSharedPtr<FUICommandInfo> MeasureDistanceTool;
	TSharedPtr<FUICommandInfo> SurfacePointTool;

protected:
	TMap<FName, TArray<TSharedPtr<FUICommandInfo>>> Commands;
};
