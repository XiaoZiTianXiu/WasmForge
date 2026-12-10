// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditorUtilityBlueprint.h"

/////////////////////////////////////////////////////
// UEditorUtilityBlueprint

#include UE_INLINE_GENERATED_CPP_BY_NAME(EditorUtilityBlueprint)

UEditorUtilityBlueprint::UEditorUtilityBlueprint(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

bool UEditorUtilityBlueprint::SupportedByDefaultBlueprintFactory() const
{
	return false;
}

bool UEditorUtilityBlueprint::AlwaysCompileOnLoad() const
{
	return true;
}
