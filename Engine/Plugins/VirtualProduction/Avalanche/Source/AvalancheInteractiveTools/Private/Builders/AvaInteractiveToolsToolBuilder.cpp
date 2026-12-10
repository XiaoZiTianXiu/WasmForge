// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Builders/AvaInteractiveToolsToolBuilder.h"
#include "EdMode/AvaInteractiveToolsEdMode.h"
#include "InteractiveToolManager.h"
#include "Tools/AvaInteractiveToolsToolBase.h"
#include "Tools/UEdMode.h"

UAvaInteractiveToolsToolBuilder* UAvaInteractiveToolsToolBuilder::CreateToolBuilder(UEdMode* InEdMode, 
	TSubclassOf<UAvaInteractiveToolsToolBase> InToolClass)
{
	check(InEdMode);

	UClass* ToolClassLocal = InToolClass.Get();
	check(ToolClassLocal && !(ToolClassLocal->ClassFlags & EClassFlags::CLASS_Abstract));

	UAvaInteractiveToolsToolBuilder* NewToolBuilder = NewObject<UAvaInteractiveToolsToolBuilder>(InEdMode);
	NewToolBuilder->ToolClass = InToolClass;
	return NewToolBuilder;
}

UInteractiveTool* UAvaInteractiveToolsToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	return NewObject<UAvaInteractiveToolsToolBase>(SceneState.ToolManager, ToolClass);
}

UAvaInteractiveToolsToolBuilder::UAvaInteractiveToolsToolBuilder()
{
}
