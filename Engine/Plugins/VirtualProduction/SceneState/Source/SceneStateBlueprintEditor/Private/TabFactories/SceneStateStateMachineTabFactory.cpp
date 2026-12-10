// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneStateStateMachineTabFactory.h"
#include "SceneStateBlueprintEditor.h"
#include "Widgets/SNullWidget.h"

#define LOCTEXT_NAMESPACE "SceneStateStateMachineTabFactory"

namespace UE::SceneState::Editor
{

const FName FStateMachineTabFactory::TabId(TEXT("SceneStateStateMachine"));

FStateMachineTabFactory::FStateMachineTabFactory(const TSharedRef<FSceneStateBlueprintEditor>& InEditor)
	: FTabFactory(TabId, InEditor)
{
	TabIcon             = FSlateIcon(FAppStyle::GetAppStyleSetName(), "GraphEditor.StateMachine_16x");
	TabLabel            = LOCTEXT("TabLabel", "State Machines");
	ViewMenuTooltip     = LOCTEXT("ViewMenuTooltip", "State Machines");
	ViewMenuDescription = LOCTEXT("ViewMenuDescription", "State Machines");
	bIsSingleton        = true;
}

TSharedRef<SWidget> FStateMachineTabFactory::CreateTabBody(const FWorkflowTabSpawnInfo& InInfo) const
{
	TSharedPtr<FSceneStateBlueprintEditor> Editor = GetEditor();
	if (!Editor.IsValid())
	{
		return SNullWidget::NullWidget;
	}
	return Editor->CreateStateMachineMenu();
}

} // UE::SceneState::Editor

#undef LOCTEXT_NAMESPACE 
