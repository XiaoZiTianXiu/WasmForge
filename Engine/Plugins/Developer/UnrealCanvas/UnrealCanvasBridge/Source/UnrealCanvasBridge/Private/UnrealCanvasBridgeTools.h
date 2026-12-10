// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IModelContextProtocolTool.h"
#include "UnrealCanvasMCPToolMacro.h"

/**
 * MCP tool: returns connection status and MRG preset configuration.
 * Tool name: GetStatus
 */
struct FUnrealCanvasStatusTool : public IModelContextProtocolTool
{
	virtual FString GetName() const override { return TEXT("GetStatus"); }
	virtual FString GetDescription() const override;
	virtual FModelContextProtocolToolResult Run(const TSharedPtr<FJsonObject>& Params) override;
};

/**
 * MCP tool: returns the render pass names from the MRG preset's output node
 * branches. These match the 'passName' annotations on TriggerMRGRender images.
 * Also reports the statically-enumerated captures each branch is expected to
 * produce (beauty-when-written plus enabled post-process materials), so the
 * frontend can create capture-level output pins.
 * Tool name: GetMRGPasses
 */
struct FUnrealCanvasPassesTool : public IModelContextProtocolTool
{
	virtual FString GetName() const override { return TEXT("GetMRGPasses"); }
	virtual FString GetDescription() const override;
	virtual TSharedPtr<FJsonObject> GetInputJsonSchema() const override;
	virtual FModelContextProtocolToolResult Run(const TSharedPtr<FJsonObject>& Params) override;
};

/**
 * MCP tool: returns the variables defined in the configured MRG preset with their names,
 * types and current default values (as serialized strings).
 * Tool name: GetMRGVariables
 */
struct FUnrealCanvasVariablesTool : public IModelContextProtocolTool
{
	virtual FString GetName() const override { return TEXT("GetMRGVariables"); }
	virtual FString GetDescription() const override;
	virtual FModelContextProtocolToolResult Run(const TSharedPtr<FJsonObject>& Params) override;
};

/**
 * MCP tool: triggers a Movie Render Graph render from the current editor viewport.
 * Returns one image per output branch. Each image's annotations include
 * passName (the branch label, matching GetMRGPasses) and subResourceName (raw).
 * The call is async — completion fires via OnComplete when the render finishes.
 * Tool name: TriggerMRGRender
 */
DECLARE_UNREALCANVAS_MCP_TOOL_ASYNC(FUnrealCanvasRenderTool, "TriggerMRGRender");

/**
 * MCP tool: triggers a Movie Render Graph render against a Level Sequence and
 * returns one frame-directory path per output branch. The configured MRG
 * preset supplies the branch list and variables; PNG output nodes are spliced
 * in at runtime so no preset author action is required. Frames are written to
 * per-branch subdirectories under the project's Saved/UnrealCanvasSequenceRender
 * folder and the caller is responsible for converting them to video.
 * Tool name: TriggerSequenceRender
 */
DECLARE_UNREALCANVAS_MCP_TOOL_ASYNC(FUnrealCanvasSequenceRenderTool, "TriggerSequenceRender");

/**
 * MCP tool: object repositioning. Loads the Level Snapshot captured at an
 * earlier Viewport Render from its cached blob (the `sceneStateBlobPath` input), diffs
 * it against the edited scene, and authors a transient sequence: each moved object is
 * animated A→B, added objects flip visible at the midpoint, removed objects are
 * re-spawned (present until the midpoint), and the camera is animated from the saved
 * render pose to the current viewport pose. Then renders it — returning the same
 * per-branch frame-directory shape as TriggerSequenceRender. A camera-only change (no
 * object edits) is valid. Tool name: BuildAndRenderRepositionSequence.
 */
DECLARE_UNREALCANVAS_MCP_TOOL_ASYNC(FUnrealCanvasBuildAndRenderRepositionSequenceTool, "BuildAndRenderRepositionSequence");

/**
 * MCP tool: save a captured scene-state Level Snapshot (loaded from the
 * cached sceneStateBlobPath an object-reposition-capable render stamped on its result)
 * into the content browser under <GeneratedContentRoot>/SceneState, so the user can inspect it or
 * APPLY it to recover the captured scene state. Returns the saved asset's object path.
 * Drives the canvas node's on-demand "Import Level Snapshot" action. Tool name:
 * SaveSceneSnapshot.
 */
DECLARE_UNREALCANVAS_MCP_TOOL_ASYNC(FUnrealCanvasSaveSceneSnapshotTool, "SaveSceneSnapshot");

/**
 * MCP tool: starts streaming the editor viewport as raw 8-bit RGBA frames over TCP.
 * Tool name: StartViewportStream
 */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasStartViewportStreamTool, "StartViewportStream");

/**
 * MCP tool: changes how many frames a second the running viewport stream captures, without restarting it.
 * Tool name: SetViewportStreamFps
 */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasSetViewportStreamFpsTool, "SetViewportStreamFps");

/**
 * MCP tool: stops the viewport streaming TCP server.
 * Tool name: StopViewportStream
 */
struct FUnrealCanvasStopViewportStreamTool : public IModelContextProtocolTool
{
	virtual FString GetName() const override { return TEXT("StopViewportStream"); }
	virtual FString GetDescription() const override;
	virtual FModelContextProtocolToolResult Run(const TSharedPtr<FJsonObject>& Params) override;
};

/**
 * MCP tool: imports a mesh file into the content browser (if not already imported)
 * and spawns it as a StaticMeshActor in the editor level at the given location and
 * rotation (world space, Unreal centimeter units).
 * If no MeshPath is provided, falls back to the engine's built-in sphere.
 * Tool name: SpawnMeshAt
 */
DECLARE_UNREALCANVAS_MCP_TOOL_ASYNC(FUnrealCanvasSpawnMeshAtTool, "SpawnMeshAt");

/**
 * MCP tool: imports a 2:1 equirectangular PNG into the content browser as a
 * UTexture2D, creates a matching unlit two-sided material that samples it,
 * and spawns / updates a sphere AStaticMeshActor in the current level that
 * uses the material as a visible 360° skybox. By default also imports the
 * same equirect as a UTextureCube (longlat) and spawns / updates a tagged
 * ASkyLight using it as SourceType=SLS_SpecifiedCubemap so the scene
 * actually lights from the equirect — the visible sphere is unlit and
 * contributes no IBL on its own.
 *
 * On rerun with the same ActorTag the existing actor is moved/re-textured
 * rather than duplicated, so iterating on equirect generations updates the
 * scene in place. Re-imports stomp existing assets so a regenerated PNG
 * at the same disk path actually propagates. Default ActorTag is
 * "UnrealCanvasSkybox" — pass a unique value to keep multiple skyboxes in the
 * same level.
 *
 * Tool name: SetSkybox
 */
DECLARE_UNREALCANVAS_MCP_TOOL_ASYNC(FUnrealCanvasSetSkyboxTool, "SetSkybox");

/**
 * MCP tool: sets the active level editor viewport camera to match a Unreal Canvas Camera pin value.
 * Accepts a Camera JSON string: { transform: { location, rotation }, intrinsics: { fov_h } }.
 * Tool name: SetCamera
 */
DECLARE_UNREALCANVAS_MCP_TOOL_ASYNC(FUnrealCanvasSetCameraTool, "SetCamera");

/**
 * MCP tool: prints a message to the Unreal Output Log (and optionally on-screen).
 * Tool name: PrintToLog
 */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasPrintToLogTool, "PrintToLog");

/**
 * MCP tool: imports a file (e.g. GLB mesh) into the Unreal content browser.
 * Shows a save-as dialog for the user to pick a destination folder and asset name.
 * Import options are applied automatically (bAutomated=true, no interactive config).
 * Tool name: ImportAsset
 */
DECLARE_UNREALCANVAS_MCP_TOOL_ASYNC(FUnrealCanvasImportAssetTool, "ImportAsset");

/**
 * MCP tool: exports a Static or Skeletal mesh asset from the content browser to
 * a .glb file on disk (via the GLTFExporter plugin) and returns the path. Lets
 * the Unreal Canvas Mesh Input node feed an existing UE asset into the rigging / mesh
 * pipeline. Tool name: ExportAsset. Runs on the game thread (RunAsync).
 */
DECLARE_UNREALCANVAS_MCP_TOOL_ASYNC(FUnrealCanvasExportAssetTool, "ExportAsset");

/**
 * MCP tool: returns the assets currently selected in the content browser as
 * [{ path, name, class }]. Lets the Unreal Canvas assistant act on the user's
 * selection (e.g. "rig the selected mesh" → Mesh Input + Auto-Rig). Reads Slate
 * selection state, so it runs on the game thread (RunAsync). Tool name:
 * GetSelectedAssets.
 */
DECLARE_UNREALCANVAS_MCP_TOOL_ASYNC(FUnrealCanvasGetSelectedAssetsTool, "GetSelectedAssets");

/**
 * MCP tool: queries the Unreal Asset Registry for assets of a given class.
 * Used by the Unreal Canvas frontend to populate asset pickers (e.g. MRG preset, Level Sequence).
 * Tool name: GetAssetsByType
 */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasGetAssetsByTypeTool, "GetAssetsByType");

/**
 * MCP tool: sends the caller's message (plus a hidden-context blob — serialized
 * canvas node context assembled by the Unreal Canvas frontend) to the in-editor AI
 * Assistant (EDA), opening its panel. Refuses while the assistant is
 * mid-generation, since acting then either corrupts the tool_use/tool_result
 * sequence or abandons the in-flight turn. Returns the canonical conversation id
 * AS SOON AS the message is bound — it does NOT await the multi-round agent
 * reply (that renders in the EDA panel).
 *
 * Two shapes, split on whether a conversationId is supplied:
 *  - supplied  → UAIAssistantInstance::SendTextMessage continues it.
 *  - omitted   → UAIAssistantInstance::CreateConversation FIRST, applying the
 *                `systemPrompt` / `devOptions` params, then sends into the id it
 *                returns. Creating explicitly is the point: the implicit
 *                "empty id mints one" path takes no system prompt, so every
 *                canvas conversation ran with no durable framing and only
 *                `hiddenContext` — which is re-sent every turn — to carry it.
 *                Durable role/constraints belong in the system prompt; volatile
 *                per-turn state stays in hiddenContext.
 *
 * The prompt text itself is Unreal Canvas's (the canvas system prompt in
 * src/lib/unreal/askAssistant.ts in the web frontend repo) so it can change with a frontend
 * build; this tool only forwards it, with a minimal built-in fallback.
 *
 * Async (RunAsync), NOT the DECLARE_UNREALCANVAS_MCP_TOOL macro: the macro generates
 * a synchronous Run, but both entry points return a UAsyncFunctionResultString*,
 * so completion is deferred — and the create path chains two of them.
 * Tool name: AskAssistant.
 */
struct FUnrealCanvasAskAssistantTool : public IModelContextProtocolTool
{
	virtual FString GetName() const override { return TEXT("AskAssistant"); }
	virtual FString GetDescription() const override;
	virtual TSharedPtr<FJsonObject> GetInputJsonSchema() const override;
	virtual void RunAsync(
		const FModelContextProtocolToolRequestId& RequestId,
		const TSharedPtr<FJsonObject>& Params,
		const FResultCallback& OnComplete) override;
};

/**
 * MCP tool: reports whether the in-editor AI Assistant (EDA) is currently
 * generating a reply, as { "busy": bool }. Read-only. The Unreal Canvas canvas uses
 * this to gray out its "Ask the Assistant" affordance while the assistant is
 * mid-turn (the EDA is single-active-operation). Async (RunAsync) so the
 * generation-state set is read on the game thread. Tool name: GetAssistantStatus.
 */
struct FUnrealCanvasGetAssistantStatusTool : public IModelContextProtocolTool
{
	virtual FString GetName() const override { return TEXT("GetAssistantStatus"); }
	virtual FString GetDescription() const override;
	virtual TSharedPtr<FJsonObject> GetInputJsonSchema() const override;
	virtual void RunAsync(
		const FModelContextProtocolToolRequestId& RequestId,
		const TSharedPtr<FJsonObject>& Params,
		const FResultCallback& OnComplete) override;
};


/** MCP tool: line-trace from the perspective viewport camera through a
 *  normalized screen UV; returns the actor name at that point. */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasPickActorTool,          "PickActorAtViewportUV");

/** MCP tool: enable custom depth rendering on an actor and set its stencil value. */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasAssignStencilTool,      "AssignStencilID");

/** MCP tool: disable custom depth rendering on an actor and clear its stencil value. */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasClearStencilTool,       "ClearStencilID");

/** MCP tool: clear custom depth stencil from actors. Pass `actorNames` to scope
 *  the clear to specific actors (caller-managed list); omit it to wipe every
 *  actor in the editor world that currently has bRenderCustomDepth=true. */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasClearAllStencilsTool,   "ClearAllStencils");

/** MCP tool: update the stencil color map used by the streaming compute
 *  shaders. Each group entry maps a stencil ID to an RGB color for
 *  matte/masked-color output. */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasSetStencilColorMapTool, "SetStencilColorMap");

/** MCP tool: set near/far cm cutoffs for the depth normalize pass. Either
 *  field may be omitted or 0 to fall back to per-frame min/max in that
 *  dimension. */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasSetDepthRangeTool,      "SetDepthRange");

/** MCP tool: select the post-process stage at which scene color AND stencil
 *  compositing run. Accepts "pre_postprocess" | "post_tonemap" | "post_final".
 *  Default is post_final. Cascades automatically when the chosen stage's PP
 *  pass isn't enabled in the project: post_final -> post_tonemap ->
 *  pre_postprocess. */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasSetCaptureStageTool, "SetCaptureStage");

DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasSetCaptureAnnotationsTool, "SetCaptureAnnotations");

DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasSetShowAnnotationsInViewportTool, "SetShowAnnotationsInViewport");

DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasSetAnnotationRenderModeTool, "SetAnnotationRenderMode");

/** MCP tool: enumerate placed actors of a given class in the active editor
 *  world. Generic actor counterpart to GetAssetsByType — returns
 *  { actorId, actorName, className } records (actorId is the unique object
 *  path; actorName is the display label). Used by the frontend to populate
 *  actor pickers, e.g. the Viewport Render camera source. */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasGetActorsByTypeTool, "GetActorsByType");

/** MCP tool: compute the output resolution a Viewport Render would produce for a
 *  given PresetPath + Resolution + CameraSource, without rendering. Reuses the
 *  exact conform helpers so the frontend can show a live, drift-free preview of
 *  what "Auto / Match camera" resolves to. Returns
 *  { width, height, cameraAspect, source, aspectAdjusted }. */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasResolveRenderResolutionTool, "ResolveRenderResolution");

/** MCP tool: enumerate placed camera actors for the render-node camera picker.
 *  Like GetActorsByType but camera-aware: each entry is flagged
 *  isSequenceBound (the camera is bound in the currently-open Level Sequence) and
 *  isSpawnable, and carries a 'source' (the sequence name when bound, else the
 *  level) so the picker can group Sequence Cameras above Scene Cameras, mark
 *  spawnables, and show the source instead of the class. Returns
 *  { cameras: [{ actorId, actorName, isSequenceBound, isSpawnable, source }] }. */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasGetCameraActorsTool, "GetCameraActors");
