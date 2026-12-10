// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BaseTools/ScriptableSingleClickTool.h"
#include "EditorScriptableSingleClickTool.generated.h"

/**
 * Editor-Only variant of UScriptableSingleClickTool, which gives access to Editor-Only BP functions
 */
UCLASS(MinimalAPI, Transient, Blueprintable)
class UEditorScriptableSingleClickTool : public UScriptableSingleClickTool
{
	GENERATED_BODY()
public:

};
