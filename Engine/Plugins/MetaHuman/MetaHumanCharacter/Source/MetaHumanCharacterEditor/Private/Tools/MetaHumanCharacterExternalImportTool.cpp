// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tools/MetaHumanCharacterExternalImportTool.h"
#include "Tools/MetaHumanCharacterEditorToolTargetUtil.h"

#define LOCTEXT_NAMESPACE "MetaHumanExternalImportTool"

FText UMetaHumanCharacterExternalImportTool::GetWarningText() const
{
	return FText::GetEmpty();
}

UMetaHumanCharacter* UMetaHumanCharacterExternalImportTool::GetTargetMetaHumanCharacter() const
{
	return UE::ToolTarget::GetTargetMetaHumanCharacter(Target);
}

#undef LOCTEXT_NAMESPACE
