// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditorConfigBase.h"

#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "EditorConfigSubsystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EditorConfigBase)

bool UEditorConfigBase::LoadEditorConfig()
{
	if (GEditor)
	{
		UEditorConfigSubsystem* Subsystem = GEditor->GetEditorSubsystem<UEditorConfigSubsystem>();
		if (Subsystem)
		{
			return Subsystem->LoadConfigObject(this->GetClass(), this);
		}
	}
	return false;
}

bool UEditorConfigBase::SaveEditorConfig() const
{
	if (GEditor)
	{
		UEditorConfigSubsystem* Subsystem = GEditor->GetEditorSubsystem<UEditorConfigSubsystem>();
		if (Subsystem)
		{
			return Subsystem->SaveConfigObject(this->GetClass(), this);
		}
	}
	return false;
}
