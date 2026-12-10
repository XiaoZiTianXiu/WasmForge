// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MorphTargetVertexSculptToolCommands.h"

#include "MorphTargetVertexSculptTool.h"

#define LOCTEXT_NAMESPACE "MorphTargetVertexSculptToolCommands"

FMorphTargetVertexSculptToolActionCommands::FMorphTargetVertexSculptToolActionCommands()
	: TInteractiveToolCommands<FMorphTargetVertexSculptToolActionCommands>(
		UMorphTargetVertexSculptTool::ActionCommandsContextName,
		LOCTEXT("ContextDescription", "Skeletal Mesh Morph Target Vertex Sculpt Tool"),
		NAME_None,
		FAppStyle::GetAppStyleSetName())
{
}

void FMorphTargetVertexSculptToolActionCommands::GetToolDefaultObjectList(TArray<UInteractiveTool*>& ToolCDOs)
{
	ToolCDOs.Add(GetMutableDefault<UMorphTargetVertexSculptTool>());
}

#undef LOCTEXT_NAMESPACE
