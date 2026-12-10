// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tools/AvaInteractiveToolsActorTool.h"
#include "AvalancheInteractiveToolsModule.h"
#include "Builders/AvaInteractiveToolsActorToolBuilder.h"

UAvaInteractiveToolsActorTool::UAvaInteractiveToolsActorTool()
{
}

void UAvaInteractiveToolsActorTool::OnRegisterTool(IAvalancheInteractiveToolsModule* InAITModule)
{
	Super::OnRegisterTool(InAITModule);

	FAvaInteractiveToolsToolParameters ToolParameters = UAvaInteractiveToolsActorToolBuilder::CreateToolParameters(
	    Category,
	    Command,
	    Identifier,
	    Priority,
	    ActorClass,
	    GetClass()
    );
	
	InAITModule->RegisterTool(Category, MoveTemp(ToolParameters));
}