// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaTickerActorTool.h"
#include "AvaEditorCommands.h"
#include "Builders/AvaInteractiveToolsToolBuilder.h"
#include "Framework/Ticker/AvaTickerActor.h"

UAvaTickerActorTool::UAvaTickerActorTool()
{
	ActorClass = AAvaTickerActor::StaticClass();
}

void UAvaTickerActorTool::OnRegisterTool(IAvalancheInteractiveToolsModule* InAITModule)
{
	Super::OnRegisterTool(InAITModule);

	FAvaInteractiveToolsToolParameters ToolParameters = CreateDefaultToolParameters();
	ToolParameters.UICommand = FAvaEditorCommands::Get().TickerTool;

	InAITModule->RegisterTool(IAvalancheInteractiveToolsModule::CategoryNameActor, MoveTemp(ToolParameters));
}
