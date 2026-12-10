// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "DynamicMeshProcessor.h"

#include "EditorDynamicMeshProcessor.generated.h"

// Editor-only variant of UDynamicMeshProcessorBlueprint.
// Blueprints with this parent class can use editor-only blueprint nodes
// (e.g. from GeometryScriptingEditor) that are not available to runtime blueprints.
UCLASS(MinimalAPI, Abstract, BlueprintType, Blueprintable)
class UEditorDynamicMeshProcessorBlueprint : public UDynamicMeshProcessorBlueprint
{
	GENERATED_BODY()
};
