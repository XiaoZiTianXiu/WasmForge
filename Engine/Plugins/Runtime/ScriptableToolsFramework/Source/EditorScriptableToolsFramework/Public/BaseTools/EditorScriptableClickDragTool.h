// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BaseTools/ScriptableClickDragTool.h"
#include "EditorScriptableClickDragTool.generated.h"

/**
 * Editor-Only variant of UScriptableClickDragTool, which gives access to Editor-Only BP functions
 */
UCLASS(MinimalAPI, Transient, Blueprintable)
class UEditorScriptableClickDragTool : public UScriptableClickDragTool
{
	GENERATED_BODY()
public:

};
