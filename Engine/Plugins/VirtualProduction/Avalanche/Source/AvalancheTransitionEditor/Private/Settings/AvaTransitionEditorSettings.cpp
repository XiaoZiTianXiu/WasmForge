// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Settings/AvaTransitionEditorSettings.h"
#include "AvaTransitionTree.h"
#include "AvaTransitionTreeEditorData.h"

UAvaTransitionEditorSettings::UAvaTransitionEditorSettings()
{
	CategoryName = TEXT("Motion Design");
	SectionName  = TEXT("Transition Logic");
	DefaultTemplate = FSoftObjectPath(TEXT("/Avalanche/TransitionLogic/TL_TemplateTree.TL_TemplateTree"));
}

UAvaTransitionTreeEditorData* UAvaTransitionEditorSettings::LoadDefaultTemplateEditorData() const
{
	if (UAvaTransitionTree* TemplateTree = DefaultTemplate.LoadSynchronous())
	{
		return Cast<UAvaTransitionTreeEditorData>(TemplateTree->EditorData);
	}
	return nullptr;
}

void UAvaTransitionEditorSettings::ToggleCreateTransitionLogicDefaultScene()
{
	bCreateTransitionLogicDefaultScene = !bCreateTransitionLogicDefaultScene;
}
