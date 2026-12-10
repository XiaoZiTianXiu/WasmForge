// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasBridgeTools.h"  // for DECLARE_UNREALCANVAS_MCP_TOOL + IModelContextProtocolTool
#include "UnrealCanvasToolList.h"

/** MCP tool: import a 3D Gaussian Splat .ply file from disk, persist it as a
 *  UGaussianSplat asset (foundation GaussianSplat plugin) under
 *  <GeneratedContentRoot>/Splats/Generated/, and spawn an AGaussianSplatActor wired to it
 *  in the open editor world. Default ActorTag "UnrealCanvasSplat" so re-runs replace
 *  the previous splat in place; pass a unique tag to keep multiple in one
 *  level. Returns the new actor's gsplatId.
 *
 *  Reflection-based: we resolve UGaussianSplat / AGaussianSplatActor /
 *  UGaussianSplatComponent through FindObject<UClass> rather than including the
 *  foundation plugin's headers. The plugin's classes live in Internal/ headers
 *  (not Public/), so a hard Build.cs dep would have to reach into Internal — we
 *  avoid the coupling by binding at runtime. .ply import still routes through
 *  the engine's standard asset-import pipeline, where the
 *  UGaussianSplatFactory dispatches by extension. */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasSpawnGsplatFromPLYTool, "SpawnGsplatFromPLY");

/** MCP tool: list every AGaussianSplatActor spawned by UnrealCanvasBridge in the open
 *  editor world with its gsplatId, actor path, transform, and the underlying
 *  splat-asset path. Filter is by GsplatID tag (stamped by SpawnGsplatFromPLY):
 *  actors lacking a `GsplatID:<guid>` tag are skipped, so AGaussianSplatActors
 *  created outside UnrealCanvasBridge (e.g. via drag-drop from the content browser)
 *  are excluded. */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasListGsplatsTool, "ListGsplats");

/** MCP tool: destroy a gsplat actor by gsplatId. The underlying .uasset stays
 *  on disk under <GeneratedContentRoot>/Splats/Generated/ (same orphan-asset policy as
 *  the cutout tools — manual cleanup via the content browser for now). */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasRemoveGsplatTool, "RemoveGsplat");

namespace UE::UnrealCanvasBridge
{
	void AddGsplatTools(FUnrealCanvasToolList& OutTools);
}
