// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Blueprint/PCGBlueprintBaseElement.h"

#include "PCGEditorBlueprintElement.generated.h"

/**
 * Editor-only PCG Blueprint Element base class.
 *
 * Subclass this from a Blueprint when you want your PCG node to call editor-only
 * Blueprint nodes such as UEditorAssetLibrary, UEditorLevelLibrary, UEditorUtilitySubsystem
 * or UAssetEditorSubsystem. Because this base class lives in the editor-only PCGEditor
 * module, Blueprints derived from it gain visibility into the full editor scripting
 * surface in the BP graph editor, mirroring how UEditorUtilityWidget exposes editor APIs
 * to Editor Utility Blueprints.
 */
UCLASS(MinimalAPI, Abstract, BlueprintType, Blueprintable, hidecategories = (Object), meta = (DisplayName = "PCG Editor Blueprint Element"))
class UPCGEditorBlueprintElement : public UPCGBlueprintBaseElement
{
	GENERATED_BODY()

public:
	UPCGEditorBlueprintElement();
};
