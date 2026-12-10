// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ScriptableInteractiveTool.h"
#include "EditorScriptableInteractiveTool.generated.h"

/**
 * Editor-Only variant of UScriptableInteractiveTool, which gives access to Editor-Only BP functions
 */
UCLASS(MinimalAPI, Transient, Blueprintable)
class UEditorScriptableInteractiveTool : public UScriptableInteractiveTool
{
	GENERATED_BODY()
public:

};


UCLASS(MinimalAPI, Transient, Blueprintable)
class UEditorScriptableInteractiveToolPropertySet : public UScriptableInteractiveToolPropertySet
{
	GENERATED_BODY()
public:

};
