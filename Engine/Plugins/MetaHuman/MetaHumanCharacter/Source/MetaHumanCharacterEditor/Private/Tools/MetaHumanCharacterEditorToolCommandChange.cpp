// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCharacterEditorToolCommandChange.h"
#include "Editor/EditorEngine.h"

extern UNREALED_API UEditorEngine* GEditor;

void FMetaHumanCharacterEditorFaceEvaluationSettingsCommandChange::Apply(UObject* InObject)
{
	UMetaHumanCharacter* Character = CastChecked<UMetaHumanCharacter>(InObject);
	GEditor->GetEditorSubsystem<UMetaHumanCharacterEditorSubsystem>()->CommitFaceEvaluationSettings(Character, NewSettings);
	OnSettingsUpdateDelegate.ExecuteIfBound(ToolManager, NewSettings);
}

void FMetaHumanCharacterEditorFaceEvaluationSettingsCommandChange::Revert(UObject* InObject)
{
	UMetaHumanCharacter* Character = CastChecked<UMetaHumanCharacter>(InObject);
	GEditor->GetEditorSubsystem<UMetaHumanCharacterEditorSubsystem>()->CommitFaceEvaluationSettings(Character, OldSettings);
	OnSettingsUpdateDelegate.ExecuteIfBound(ToolManager, OldSettings);
}
