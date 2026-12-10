// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BaseTools/ScriptableModularBehaviorTool.h"
#include "EditorScriptableModularBehaviorTool.generated.h"

/**
 * Editor-Only variant of UScriptableModularBehaviorTool, which gives access to Editor-Only BP functions
 */
UCLASS(MinimalAPI, Transient, Blueprintable)
class UEditorScriptableModularBehaviorTool : public UScriptableModularBehaviorTool
{
	GENERATED_BODY()
public:

};
