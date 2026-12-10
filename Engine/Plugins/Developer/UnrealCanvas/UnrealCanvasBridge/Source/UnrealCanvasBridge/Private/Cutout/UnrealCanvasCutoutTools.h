// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasBridgeTools.h"  // for DECLARE_UNREALCANVAS_MCP_TOOL + IModelContextProtocolTool
#include "UnrealCanvasToolList.h"

/** MCP tool: spawn an AUnrealCanvasCutoutActor in the open editor world from a
 *  base64-encoded PNG. The image becomes Variants[0]; intensity and label
 *  are optional. Returns the new actor's cutoutId. */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasSpawnCutoutFromPNGTool, "SpawnCutoutFromPNG");

/** MCP tool: spawn an AUnrealCanvasCutoutActor at a transform from one or more
 *  existing UTexture2D asset paths. Each path becomes a Variant; labels can
 *  be provided in parallel. Mirrors the SpawnMeshAt ergonomics for cutouts
 *  when the texture is already in the content browser. Returns cutoutId. */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasSpawnCutoutAtTool, "SpawnCutoutAt");

/** MCP tool: list every AUnrealCanvasCutoutActor in the open editor world with its
 *  CutoutID, transform, variant count, active index, and labels. */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasListCutoutsTool, "ListCutouts");

/** MCP tool: destroy a cutout actor by CutoutID. */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasRemoveCutoutTool, "RemoveCutout");

/** MCP tool: append a variant to an existing cutout from a base64-encoded
 *  PNG. Does NOT switch the active index — call SetCutoutActiveVariant to
 *  display the new variant. */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasAddCutoutVariantTool, "AddCutoutVariant");

/** MCP tool: switch which variant of a cutout is displayed. */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasSetCutoutActiveVariantTool, "SetCutoutActiveVariant");

namespace UE::UnrealCanvasBridge
{
	void AddCutoutTools(FUnrealCanvasToolList& OutTools);
}
