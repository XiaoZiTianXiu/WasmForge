// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "JsonDomBuilder.h"
#include "LevelEditorViewport.h"
#include "UnrealCanvasRenderFormat.h"
#include "Templates/SubclassOf.h"

class AActor;
class ULevelSequence;
class UMovieGraphConfig;
class UMovieGraphEvaluatedConfig;
class UMovieGraphNode;
class UMoviePipelineExecutorShot;
class UMovieSceneSubSection;
class UWorld;
class FJsonObject;

namespace UE::UnrealCanvasBridge::Render
{
	/**
	 * Resolve an MRG preset, trying in order:
	 *   1. An explicit path (e.g. from an MCP tool's PresetPath parameter).
	 *   2. The MrgPreset setting in UUnrealCanvasSettings.
	 *   3. Unreal Canvas's default preset.
	 * Returns nullptr if none could be loaded.
	 */
	UNREALCANVASRENDER_API UMovieGraphConfig* LoadMRGPreset(const FString& PresetPathOverride);

	/**
	 * Tell this module which preset the user has configured, since it has no settings of its own.
	 *
	 * Installed by whichever module owns the setting -- UnrealCanvasBridge, from
	 * `UUnrealCanvasBridgeSettings::MrgPreset`, during module startup. Inverted rather than read directly
	 * because reading it here is precisely the dependency that kept the render code trapped inside
	 * UnrealCanvasBridge, and moving the property instead would have changed its config section and quietly
	 * discarded the preset every existing user has already chosen.
	 *
	 * Optional. Unset, `LoadMRGPreset` falls through to Unreal Canvas's default preset asset, which is the
	 * same answer an unconfigured project gets today.
	 */
	UNREALCANVASRENDER_API void SetDefaultPresetProvider(TFunction<TSoftObjectPtr<UMovieGraphConfig>()> Provider);

	/** The provider installed by SetDefaultPresetProvider, or an unset TFunction. */
	UNREALCANVASRENDER_API const TFunction<TSoftObjectPtr<UMovieGraphConfig>()>& GetDefaultPresetProvider();

	/**
	 * Apply MRG variable overrides from a "Variables" object in an MCP tool's
	 * Params JSON. Keys are variable names, values are serialized strings
	 * (matching the format GetMRGVariables emits).
	 *
	 * No-op when Params is null, lacks a "Variables" field, or the field is not
	 * an object. Unknown variable names are silently skipped.
	 */
	UNREALCANVASRENDER_API void ApplyVariableOverrides(UMovieGraphConfig* WorkingConfig, const TSharedPtr<FJsonObject>& Params);
	/**
	 * Flatten a config for introspection outside an active render. The engine's own
	 * precedent is UMovieGraphGlobalGameOverridesNode::GetGameModeOverride, which passes
	 * a mostly-empty traversal context. A transient job removes the null-Job hazard --
	 * flattening never dereferences the job today, but that's an engine implementation
	 * detail this code shouldn't lean on. Returns null (with a warning) on failure.
	 */
	UNREALCANVASRENDER_API UMovieGraphEvaluatedConfig* FlattenForIntrospection(UMovieGraphConfig* Config);

	/**
	 * The (branch, sub-resource) capture-identity key, the pin-identity
	 * vocabulary. ONE composer, shared by the enumeration de-dupe and both ends
	 * of the viewport path's ordering map, so producer and consumers can't drift
	 * on delimiter or composition order. The consuming TSet/TMap<FString> fold
	 * case, deliberately: FString equality is case-insensitive, matching the
	 * collision-aware naming rule on both sides of the wire.
	 */
	UNREALCANVASRENDER_API FString CaptureKey(const FString& Branch, const FString& SubResource);

	/**
	 * Statically enumerate the captures each branch is expected to produce, mirroring
	 * FMovieGraphDeferredPass::GatherOutputPasses: the render-layer (beauty) output only
	 * when the pass node writes it to disk, plus one capture per enabled post-process
	 * material, named by the pass's Name override else the material's name. Must run on
	 * a FLATTENED config so variable-driven Select branches resolve exactly as a render
	 * with the same variable values would.
	 *
	 * Beauty's sub-resource is the renderer's RendererSubName ("beauty" by default,
	 * user-overridable), exactly what render-time identities carry. De-dupes on the
	 * capture key, first-wins.
	 */
	UNREALCANVASRENDER_API void VisitExpectedCaptures(
		const UMovieGraphEvaluatedConfig* Evaluated,
		TFunctionRef<void(const FString& Branch, const FString& SubResource, bool bIsBeauty)> Visit);

	/**
	 * Per-branch expected captures for sequence stream attribution. The beauty
	 * capture is tracked separately because it is the one stream whose files do
	 * NOT embed its sub-resource (only the PPM filename format carries
	 * {renderer_sub_name}) -- it is identified as the leftover stream.
	 */
	struct FExpectedBranchCaptures
	{
		TOptional<FString> BeautySub;
		TArray<FString> PpmSubs;
	};

	/**
	 * Flatten WorkingConfig and fold its expected captures into a per-branch map.
	 * Run it on the exact config being rendered (variables already applied) so
	 * attribution matches what the render will produce. Soft-fail: an empty map
	 * degrades attribution, not the render.
	 */
	UNREALCANVASRENDER_API TMap<FString, FExpectedBranchCaptures> EnumerateExpectedCaptureMap(UMovieGraphConfig* WorkingConfig);


	/**
	 * Given a frame filename (no directory) like "frame.beauty.0000.png",
	 * derive a printf-style pattern like "frame.beauty.%04d.png" by replacing
	 * the last run of trailing digits before the extension with %0Nd. Returns
	 * the input unchanged if no trailing digit run is present.
	 *
	 * OutFrameNumber, when provided, receives that digit run's value (0 when
	 * there is none) — the frame number and the pattern come from ONE walk, so
	 * they agree by construction.
	 *
	 * Used to report an accurate filePattern back to the Unreal Canvas adapter after
	 * MRG resolves tokens like {layer_name} that the adapter cannot predict.
	 */
	UNREALCANVASRENDER_API FString DeriveFramePattern(const FString& Filename, int32* OutFrameNumber = nullptr);

	/**
	 * Splice a caller-built output node into every non-Globals branch of the
	 * graph's output node. The callback receives the branch label and returns
	 * the node to insert (or nullptr to skip the branch); the helper handles
	 * the edge rewiring (disconnect upstream→output, connect upstream→new→output).
	 *
	 * Returns the number of branches successfully spliced. If OutBranchNames is
	 * provided, the successful branch labels are appended in traversal order.
	 */
	/**
	 * The render-layer branches a preset will write, in graph order, without modifying it.
	 *
	 * The same set `SpliceOutputNodePerBranch` walks -- the output node's connected, non-Globals branch
	 * pins -- asked as a question rather than as a side effect of splicing. A node needs it to mint one
	 * output pin per pass BEFORE anything has run: the pins are the graph's shape, and a user wiring a
	 * Depth pass into another node cannot wait for a render to find out the pin exists.
	 */
	UNREALCANVASRENDER_API TArray<FName> ListRenderBranches(UMovieGraphConfig* Config);

	UNREALCANVASRENDER_API int32 SpliceOutputNodePerBranch(
		UMovieGraphConfig* Config,
		TFunctionRef<UMovieGraphNode*(FName BranchLabel)> MakeNode,
		TArray<FString>* OutBranchNames = nullptr);

	/**
	 * True when the given capture — identified by (branch, sub-resource), the
	 * pin-identity key — is the depth pass. Depth-ness lives on the
	 * sub-resource: a post-process material named "depth" is depth whichever
	 * branch carries it (the single-branch preset puts it beside beauty on
	 * DefaultLayer; the legacy branch-per-AOV preset named both branch and PPM
	 * "Depth"). A capture with no sub-resource falls back to the branch-name
	 * convention. Case-insensitive to match FString/FName semantics. Centralised
	 * so the single-frame raw-depth .npy emitter and AddDepthNormalization agree
	 * on what counts as depth.
	 */
	UNREALCANVASRENDER_API bool IsDepthCapture(FStringView BranchName, FStringView SubResourceName);

	/**
	 * Give each enabled depth pass in the graph and its subgraphs Movie Render Graph image operators that map
	 * it to 0-1 with near white: depth as gray, its reciprocal, then the values above zero remapped from their
	 * 1st to their 98th percentile, so pixels without depth are black. Outputs that store integers (PNG, video)
	 * apply them as they write and EXR keeps the depth (see UE::MovieGraph::AddImageOperations). A depth pass
	 * is a post-process pass whose capture IsDepthCapture names; operators it already had are replaced. Call
	 * on the duplicated WorkingConfig before rendering.
	 */
	UNREALCANVASRENDER_API void AddDepthNormalization(UMovieGraphConfig* Config);

	/**
	 * Force bHighPrecisionOutput on every AdditionalPostProcessMaterials entry of
	 * every pass node in the graph and its subgraphs, so data passes (depth,
	 * normals, anything a user consumes as non-beauty) arrive at the spliced
	 * output nodes as float pixels instead of being clamped to 8-bit by the
	 * accumulator. The raw-depth .npy emitter needs the real values; leaving the
	 * flag to preset authoring would let an unchecked box silently regress it.
	 * Reached by name via reflection (MRG declares the PPM array per pass
	 * subclass, not on a common base); node classes without the array quietly
	 * no-op. Call on the duplicated WorkingConfig before rendering.
	 */
	UNREALCANVASRENDER_API void ForcePpmHighPrecision(UMovieGraphConfig* Config);

	/**
	 * Build the PresetPath and Variables JSON schema property descriptors shared
	 * by every MRG-driven MCP tool's GetInputJsonSchema. Callers add them to a
	 * "properties" object alongside any tool-specific properties.
	 */
	UNREALCANVASRENDER_API FJsonDomBuilder::FObject BuildPresetPathSchemaProp();
	UNREALCANVASRENDER_API FJsonDomBuilder::FObject BuildVariablesSchemaProp();

	// ------------------------------------------------------------------------
	// Output-resolution control
	//
	// A camera whose aspect differs from the MRG OutputResolution gets pillar/
	// letterboxed (the deferred pass insets the constrained camera aspect inside
	// the output). The control separates two orthogonal choices:
	//   - bMatchCameraAspect: when true, the output *aspect* follows the resolved
	//     camera (no bars by construction for a single-camera source) and the size
	//     selection supplies only the magnitude (its long edge). When false, the
	//     size is used literally and an off-aspect camera boxes.
	//   - Size: the magnitude/literal dimensions (preset, a 16:9 tier, or custom).
	// ------------------------------------------------------------------------

	/** Output-size selection. Orthogonal to bMatchCameraAspect. */
	enum class EUnrealCanvasResolutionSize : uint8
	{
		Preset,   // the MRG preset's configured OutputResolution
		P1080,    // 1920x1080 nominal
		P1440,    // 2560x1440 nominal
		P2160,    // 3840x2160 nominal
		Custom,   // explicit width x height
	};

	struct FUnrealCanvasResolutionRequest
	{
		/** True (default): aspect from the camera, size gives only the magnitude. */
		bool bMatchCameraAspect = true;
		EUnrealCanvasResolutionSize Size = EUnrealCanvasResolutionSize::Preset;
		/** Explicit pixel dimensions when Size == Custom. */
		FIntPoint Custom = FIntPoint::ZeroValue;
	};

	/**
	 * Parse the optional "Resolution" object out of an MCP tool's Params JSON
	 * ({ "matchAspect": bool, "size": "preset"|"1080p"|"1440p"|"2160p"|"custom",
	 * "width": W, "height": H }). Returns false (leaving Out at its default:
	 * match-aspect + preset) when the field is absent or malformed.
	 */
	UNREALCANVASRENDER_API bool ParseResolutionRequest(const TSharedPtr<FJsonObject>& Params, FUnrealCanvasResolutionRequest& Out);

	/**
	 * Compute the final pixel resolution from a request, the resolved camera aspect
	 * (width/height), and the preset config's current OutputResolution. Both axes are
	 * rounded to even (mod-2, min 2) so libx264 (yuv420p, no scale/pad — ffmpeg.rs:168)
	 * never sees odd dimensions.
	 *  - The Size resolves to a literal WxH (preset → ConfigResolution; tiers → 16:9;
	 *    custom → Req.Custom).
	 *  - bMatchCameraAspect with a usable aspect (> 0): keep the literal's long edge
	 *    as the magnitude, derive the short edge from the camera aspect.
	 *  - Otherwise (match off, or aspect <= 0): the literal size, verbatim. No square
	 *    is ever invented — an unreadable camera just yields the chosen size.
	 *
	 * When bOutAspectAdjusted is non-null, it's set true only when match is on with a
	 * usable aspect AND the camera aspect differs from the chosen size's own nominal
	 * aspect — i.e. the output won't be that size's shape. The live preview surfaces
	 * this as an amber hint across every tier (not just Custom).
	 */
	UNREALCANVASRENDER_API FIntPoint ResolveConformedResolution(const FUnrealCanvasResolutionRequest& Req, float CameraAspect, FIntPoint ConfigResolution, bool* bOutAspectAdjusted = nullptr);

	/**
	 * Set OutputResolution (+ bOverride_OutputResolution) on the Globals branch's
	 * Global Output Setting node of the duplicated WorkingConfig. Mirrors how the
	 * sequence path sets OutputDirectory. Returns false and fills OutError if the
	 * config has no Global Output Setting node on the Globals branch.
	 */
	UNREALCANVASRENDER_API bool ConformOutputResolution(UMovieGraphConfig* WorkingConfig, FIntPoint Resolution, FString& OutError);

	/**
	 * Full conform step shared by the still and sequence render paths: parse the
	 * "Resolution" request from Params, resolve it against CameraAspect + the config's
	 * current resolution, and apply it to WorkingConfig. OutConformed receives the applied
	 * resolution; OutError is filled on the one hard failure (no Global Output Setting node).
	 * Returns false only on that failure — the caller logs a warning and renders at the
	 * pipeline default. The caller supplies CameraAspect (each path derives it differently).
	 */
	UNREALCANVASRENDER_API bool ConformRenderResolution(UMovieGraphConfig* WorkingConfig, const TSharedPtr<FJsonObject>& Params, float CameraAspect, FIntPoint& OutConformed, FString& OutError);

	/** Read the config's current OutputResolution (zero FIntPoint if no Global Output node). */
	UNREALCANVASRENDER_API FIntPoint GetConfigResolution(UMovieGraphConfig* WorkingConfig);

	/**
	 * Aspect (width/height) of the camera the CurrentViewport render will use,
	 * read from the active editor viewport. Resolution order mirrors what
	 * QuickRender bakes into the spawned camera (MovieGraphQuickRender.cpp:914/1358):
	 * piloted actor's camera component (cine filmback, else constrained AspectRatio)
	 * → viewport AspectRatio. Returns <= 0 when indeterminate (caller skips conform).
	 */
	UNREALCANVASRENDER_API float ReadActiveViewportCameraAspect();

	/**
	 * The editor viewport client the render reads from: GCurrentLevelEditingViewportClient
	 * when it's a perspective view, else the first perspective level viewport client. Returns
	 * null when none exists. Single source of the "which viewport" policy so the aspect read,
	 * the Piloted-camera spawn, and the post-render pilot restore can't disagree.
	 */
	UNREALCANVASRENDER_API FLevelEditorViewportClient* FindActivePerspectiveViewportClient();

	/** Build the "Resolution" JSON schema property descriptor shared by MRG tools. */
	UNREALCANVASRENDER_API FJsonDomBuilder::FObject BuildResolutionSchemaProp();

	// ------------------------------------------------------------------------
	// Camera source
	//
	// Lets a render node choose which camera to render from: the active editor
	// viewport (default — existing behaviour) or a specific placed camera actor.
	// A "specific camera" is plumbed by piloting the editor viewport to it before
	// BeginQuickRender (QuickRender's CurrentViewport mode duplicates whatever the
	// viewport pilots), then restoring the prior pilot afterwards. This also makes
	// the Auto aspect deterministic — read straight from the chosen camera's
	// filmback rather than from "whatever the viewport happened to show."
	// ------------------------------------------------------------------------

	/**
	 * The render's camera source, parsed from the "mode" string. Mutually exclusive —
	 * one closed value rather than a set of parallel bools — so consumers switch on one
	 * thing and illegal combinations are unrepresentable.
	 *   - Unspecified: no CameraSource supplied; each render path applies its own default
	 *     (still → active viewport; sequence → the sequence's own Camera Cuts).
	 *   - Viewport: the editor viewport's current/piloted camera ("Piloted"; on a sequence
	 *     render, override the whole timeline with a camera matching the viewport).
	 *   - SequenceCuts: the Level Sequence's authored Camera Cuts (no single aspect).
	 *   - Actor: a specific placed camera (ActorId/ActorName).
	 */
	enum class EUnrealCanvasCameraSourceMode : uint8
	{
		Unspecified,
		Viewport,
		SequenceCuts,
		Actor,
	};

	struct FUnrealCanvasCameraSource
	{
		EUnrealCanvasCameraSourceMode Mode = EUnrealCanvasCameraSourceMode::Unspecified;
		/** Object path of the chosen camera actor (preferred, unique). Actor mode only. */
		FString ActorId;
		/** Display label fallback, consulted only when ActorId fails to resolve. */
		FString ActorName;

		/** Actor mode with a usable identifier — the only state that pilots/overrides to a placed camera. */
		bool UsesSpecificActor() const
		{
			return Mode == EUnrealCanvasCameraSourceMode::Actor && (!ActorId.IsEmpty() || !ActorName.IsEmpty());
		}
		/** The sequence's own Camera Cuts (cuts may mix aspects → literal size, no single aspect to match). */
		bool UsesSequenceCuts() const { return Mode == EUnrealCanvasCameraSourceMode::SequenceCuts; }
		/** "Piloted" — render through the editor viewport's current camera. */
		bool UsesViewportPilot() const { return Mode == EUnrealCanvasCameraSourceMode::Viewport; }
	};

	/**
	 * Parse the optional "CameraSource" object out of an MCP tool's Params JSON
	 * ({ "mode": "viewport"|"actor", "actorId": "...", "actorName": "..." }).
	 * Returns false (leaving Out at its active-viewport default) when absent.
	 */
	UNREALCANVASRENDER_API bool ParseCameraSource(const TSharedPtr<FJsonObject>& Params, FUnrealCanvasCameraSource& Out);

	/**
	 * Resolve a specific camera source to a placed AActor in the editor world.
	 * Prefers ActorId (object path), falls back to ActorName (display label).
	 * Returns nullptr when the source is "active viewport" (not specific) or the
	 * actor can't be found — callers keep the active-viewport behaviour.
	 */
	UNREALCANVASRENDER_API AActor* ResolveCameraActor(const FUnrealCanvasCameraSource& Source);

	/**
	 * Aspect (width/height) of a specific camera actor's camera component:
	 * cine filmback (SensorWidth/SensorHeight), else constrained AspectRatio.
	 * Returns <= 0 when the actor has no usable camera component.
	 */
	UNREALCANVASRENDER_API float ReadCameraActorAspect(const AActor* CameraActor);

	/**
	 * Read a specific camera actor's view — world location/rotation and horizontal
	 * FOV (degrees) — so the render's Camera output pin reports the camera actually
	 * rendered from rather than the viewport we transiently piloted. Returns false
	 * when the actor has no camera component (caller keeps the viewport's values).
	 */
	UNREALCANVASRENDER_API bool ReadCameraActorView(const AActor* CameraActor, FVector& OutLocation, FRotator& OutRotation, float& OutFovH);

	/** Build the "CameraSource" JSON schema property descriptor shared by MRG tools. */
	UNREALCANVASRENDER_API FJsonDomBuilder::FObject BuildCameraSourceSchemaProp();

	// ------------------------------------------------------------------------
	// Viewport look
	//
	// The subset of MRG Quick Render's "Apply Viewport Look" that Unreal Canvas's render
	// nodes expose. Wire form: an optional "ViewportLookFlags" object of booleans
	// ({ "visibility": true, "showFlags": true, "viewMode": true }). Absent, or
	// every flag false, means "render the graph exactly as authored".
	//
	// The still path hands the same bits to Quick Render, which mutates its own
	// duplicate graph. The sequence path bypasses Quick Render, so
	// ApplyViewportLookToConfig replicates what Quick Render does: inject an
	// Apply Viewport Look node on Globals (the render-time half -- show flags and
	// view mode are read off the node per frame) and, for visibility, autogen
	// collection + modifier pairs partitioning the editor world by IsHiddenEd
	// (the submit-time half). Sublevel visibility (Quick Render's utility
	// subsequence with Level Visibility tracks) is NOT replicated -- per-actor
	// visibility only.
	//
	// View mode is refused -- never silently dropped -- while the viewport is in a
	// Buffer Visualization mode. MRG's additional post-process materials ride the
	// renderer's buffer-visualization pipe path, and AddVisualizeGBufferPass
	// (PostProcessVisualizeBuffer.cpp) returns from its single-active-material
	// branch before dispatching those pipes, so every PPM capture (depth, normal,
	// ...) would never arrive and the render would hang waiting for them. Every
	// other view mode (Lit, Unlit, Lighting Only, Detail Lighting, Wireframe, ...)
	// leaves the pipes alone. MRG itself forbids VMI_VisualizeBuffer on its
	// renderer nodes for the same reason: buffer visualizations are PPMs there.
	// This refusal is a workaround for that engine gap; once the engine clamps or
	// dispatches correctly, ResolveViewportLook's refusal branch can go.
	//
	// Known engine gap (2026-09): MRG's collection-to-PIE actor lookup matches by
	// level package name, which never matches World Partition's generated cell
	// levels, so Visibility is a silent no-op on WP maps -- for Quick Render too.
	// ------------------------------------------------------------------------

	struct FUnrealCanvasViewportLook
	{
		/** Match per-actor editor visibility (IsHiddenEd) in the render. */
		bool bVisibility = false;
		/** Apply the active viewport's engine show flags (Show menu). */
		bool bShowFlags = false;
		/** Apply the active viewport's view mode (Lit, Unlit, Lighting Only, ...). */
		bool bViewMode = false;

		bool Any() const
		{
			return bVisibility || bShowFlags || bViewMode;
		}
	};

	/**
	 * Parse the optional "ViewportLookFlags" object out of an MCP tool's Params
	 * and refuse what MRG cannot honour (bViewMode while the viewport is in Buffer
	 * Visualization). Returns false with a user-facing OutError only on refusal;
	 * absent/unknown keys leave Out at its all-false default. Needs only Params
	 * and the viewport client -- call before loading or duplicating any graph.
	 */
	UNREALCANVASRENDER_API bool ResolveViewportLook(const TSharedPtr<FJsonObject>& Params, FUnrealCanvasViewportLook& Out, FString& OutError);

	/** Quick Render's EMovieGraphQuickRenderViewportLookFlags bitmask for the requested flags. */
	UNREALCANVASRENDER_API int32 ToQuickRenderViewportLookFlags(const FUnrealCanvasViewportLook& Look);

	/**
	 * Sequence-path equivalent of Quick Render's viewport-look handling, applied to
	 * the duplicated config before submission. No-op when nothing is requested;
	 * false with OutError when the graph has no Globals branch or a node could not
	 * be constructed.
	 */
	UNREALCANVASRENDER_API bool ApplyViewportLookToConfig(UMovieGraphConfig* Config, const FUnrealCanvasViewportLook& Look, FString& OutError);

	/** Build the "ViewportLookFlags" JSON schema property descriptor shared by MRG render tools. */
	UNREALCANVASRENDER_API FJsonDomBuilder::FObject BuildViewportLookSchemaProp();

	/**
	 * The Globals-branch node of InNodeClass, inserting one before the graph's
	 * Output node when the branch has none. Presets that already carry the node
	 * are edited in place rather than shadowed by a second instance.
	 */
	UNREALCANVASRENDER_API UMovieGraphNode* FindOrInsertGlobalsNode(UMovieGraphConfig* Config, TSubclassOf<UMovieGraphNode> InNodeClass);

	// ------------------------------------------------------------------------
	// Sequencer focus
	//
	// Rendering "the sequence open in Sequencer" while Sequencer is drilled into a
	// subsequence or shot renders only that shot, still in the root's context so
	// the parent's trims and offsets on it (its frame range) apply.
	// ------------------------------------------------------------------------

	/**
	 * The sub-section Sequencer is currently drilled into, or nullptr when the root
	 * sequence itself is focused. Instance-precise: a shot asset reused by several
	 * shot sections only matches the section actually focused.
	 *
	 * False, with OutError set, when Sequencer is drilled in but the engine cannot resolve the
	 * focused section: reading that as the root would render every shot under the root's name.
	 */
	UNREALCANVASRENDER_API bool GetFocusedSubSection(UMovieSceneSubSection*& OutSubSection, FString& OutError);

	/** True when the shot's sub-section chain (leaf to root) passes through InSubSection. */
	UNREALCANVASRENDER_API bool ShotIsInsideSubSection(const UMoviePipelineExecutorShot* Shot, const UMovieSceneSubSection* InSubSection);

	/**
	 * Union of the root-space output ranges of every shot inside InSubSection, computed
	 * by running MRG's own shot enumeration on a scratch job (reusing its sub-sequence
	 * range math: parent trims, clips, time transforms). False when no renderable shot
	 * lies inside the focused sub-section.
	 */
	UNREALCANVASRENDER_API bool ComputeFocusedRootRange(ULevelSequence* InSequence, const UMovieSceneSubSection* InSubSection, TRange<FFrameNumber>& OutRootRange);

	/** User-facing name of the sequence a focused sub-section plays, for messages and labels. */
	UNREALCANVASRENDER_API FString FocusedSequenceName(const UMovieSceneSubSection* InSubSection);

	/**
	 * The error for a focus that leaves no renderable shot, shared by both focus paths
	 * (shot mask and clone trim). RootName is the plain root sequence asset name.
	 */
	UNREALCANVASRENDER_API FString NoFocusedShotsError(const UMovieSceneSubSection* FocusedSubSection, const FString& RootName);

	/**
	 * Aspect (width/height) the render will conform to, resolved from a tool's
	 * Params: a specific CameraSource actor's aspect, else the active viewport's.
	 * The single place that turns "CameraSource params" into an aspect — shared by
	 * the live resolution preview (ResolveRenderResolution) and mirroring what the
	 * render path reads inline. Returns <= 0 when indeterminate. Does not pilot or
	 * mutate anything. When bOutFromCamera is non-null, it reports whether the aspect
	 * came from a specific resolved camera (vs the active viewport) — so callers get the
	 * source label without resolving the actor a second time.
	 */
	UNREALCANVASRENDER_API float ResolveRenderCameraAspect(const TSharedPtr<FJsonObject>& Params, bool* bOutFromCamera = nullptr);

	/**
	 * Build a transient duplicate of SourceSequence whose Camera Cuts are overridden
	 * by a single full-range cut bound to CameraActor, so the whole sequence renders
	 * through one chosen camera. The camera is bound as a
	 * possessable (resolves across editor→PIE by the actor's stable GUID, preserving
	 * real parenting/transform — no spawnable transform-baking needed). The original
	 * asset is never modified. Returns nullptr on failure; the caller must keep a
	 * strong reference to the result (it lives in the transient package) until the
	 * render finishes.
	 */
	UNREALCANVASRENDER_API ULevelSequence* BuildCameraOverrideSequence(const ULevelSequence* SourceSequence, AActor* CameraActor);


	/**
	 * Debug aid: duplicate a (transient) ULevelSequence into a /Game asset so it can be
	 * opened in Sequencer and inspected (tracks, spawnables, keys). Saves under
	 * <GeneratedContentRoot>/RepositionSequence/. Returns the saved object path, or empty on failure.
	 * Best-effort — never blocks the render.
	 */
	/**
	 * Parse a Unreal Canvas "Camera" JSON string ({ transform: { location:{x,y,z},
	 * rotation:{pitch,yaw,roll} }, intrinsics:{ fov_h } }) into a world pose. Mirrors
	 * the parse in FUnrealCanvasSetCameraTool. Returns false when the JSON is unparseable;
	 * fields that are present are filled, the rest are left at their incoming values.
	 */
	UNREALCANVASRENDER_API bool ParseCameraPose(const FString& CameraJson, FVector& OutLocation, FRotator& OutRotation, float& OutFovH);

	UNREALCANVASRENDER_API FString SaveSequenceForInspection(ULevelSequence* Sequence);

	/**
	 * Serial render queue. MoviePipeline::DuplicateConfigRecursive crashes inside
	 * StaticAllocateObject's subobject-recycle path when a previous render's
	 * WorkingConfig is still live, and MRG can't run renders in parallel anyway
	 * (single QuickRenderSubsystem, single ActiveExecutor, single render thread).
	 * So every MRG tool feeds its work through this FIFO; one runs at a time.
	 *
	 * Start runs on the game thread via FTSTicker — never re-entered mid-callback.
	 * Start MUST cause NotifyRenderFinished to be invoked exactly once. Use
	 * FRenderTicket (below) to make this impossible to forget.
	 */
	UNREALCANVASRENDER_API void EnqueueRender(TFunction<void()> Start);

	/** Mark the current render done and pump the next queued one (if any). */
	UNREALCANVASRENDER_API void NotifyRenderFinished();

	/**
	 * RAII handle for the render queue's "in-flight" slot. Construct one
	 * (TSharedPtr<FRenderTicket>) at the top of an EnqueueRender closure; when its
	 * last reference dies, NotifyRenderFinished fires automatically.
	 *
	 * - Error paths: just `return;` — the local TSharedPtr's destructor releases.
	 * - Success path: capture the ticket by move into the OnExecutorFinished
	 *   lambda. Calling .Reset() inside the lambda releases the queue early,
	 *   letting the next render start in parallel with post-render work
	 *   (PNG encoding, frame collection) that no longer touches MRG state.
	 *
	 * This makes "forgetting to release the queue" structurally impossible — a
	 * future error branch that just returns still releases.
	 */
	struct FRenderTicket
	{
		~FRenderTicket() { NotifyRenderFinished(); }
	};

	/**
	 * Snapshot of the editor viewport's actor pilot/lock state, taken before a
	 * render kicks off so it can be restored afterwards.
	 *
	 * Background: MRG QuickRender (CurrentViewport mode) and MoviePipelinePIEExecutor
	 * both temporarily take over the editor viewport. The engine's post-render
	 * restore in UMovieGraphQuickRenderSubsystem::RestorePreRenderState resets its
	 * cached lock pointers but never calls SetActorLock / SetCinematicActorLock on
	 * the editor viewport, so a sequencer-piloted camera is silently dropped at
	 * the end of every Unreal Canvas generation. Capturing here and
	 * restoring in the executor's OnExecutorFinished puts the pilot back.
	 *
	 * The full FLevelViewportActorLock is stored by value so any aspect-ratio
	 * axis constraint set on the lock is preserved across the round-trip.
	 * FLevelEditorViewportClient is not a UObject so the restore re-resolves the
	 * current viewport client rather than caching a pointer.
	 */
	struct FViewportPilotSnapshot
	{
		FLevelViewportActorLock Lock;
		bool bWasCinematic = false;
		bool bValid = false;
	};

	/** Read the active editor viewport's cinematic or regular actor lock into a snapshot. */
	UNREALCANVASRENDER_API FViewportPilotSnapshot CaptureViewportPilot();

	/** Re-apply a previously-captured pilot to the current editor viewport, if both are still valid. */
	UNREALCANVASRENDER_API void RestoreViewportPilot(const FViewportPilotSnapshot& Snapshot);

	/**
	 * Build a transient override sequence for the "Piloted" source (mirrors
	 * QuickRender's "Use Viewport Camera in Sequence"), rendering the whole timeline through
	 * the editor viewport's current camera.
	 *   - When the viewport pilots a placed camera actor, possesses it (delegates to
	 *     BuildCameraOverrideSequence — stable GUID, cine properties preserved).
	 *   - Otherwise (free perspective, or piloting a non-camera actor) bakes the viewport's
	 *     view (location/rotation/horizontal FOV) into a SPAWNABLE camera the sequence owns,
	 *     which Sequencer instantiates in the PIE world at playback. A possessable can't be
	 *     used for the free case: a transient editor-world spawn's GUID does not survive
	 *     editor→PIE duplication, so the cut would resolve to nothing and render from origin.
	 * The original asset is never modified. Returns nullptr on failure; the caller must keep a
	 * strong reference to the result (it lives in the transient package) until the render finishes.
	 */
	UNREALCANVASRENDER_API ULevelSequence* BuildViewportCameraOverrideSequence(const ULevelSequence* SourceSequence);

	/**
	 * What a render writes per branch. See UnrealCanvasRenderFormat.h -- reflected, so a node can expose it.
	 *
	 * Aliased rather than re-declared: this namespace is where the render's own API lives, and callers
	 * inside it should not have to reach for a different name than the one on the node.
	 */
	using ESequenceRenderFormat = EUnrealCanvasSequenceRenderFormat;

	/**
	 * What a finished sequence render produced, per MRG branch.
	 *
	 * Deliberately says nothing about who asked. The render used to end by building an MCP tool result
	 * -- a JSON content array with per-branch annotations -- which meant the only way to render a
	 * sequence was to BE an MCP tool, and the Canvas node editor could not do it at all despite running
	 * in the same process. The frames on disk are the actual output; MCP's JSON and a Unreal Canvas node's
	 * artifacts are two ways of describing them, and each host now does its own.
	 */
	struct FSequenceRenderOutcome
	{
		bool bSucceeded = false;

		/** Set only when bSucceeded is false. Already phrased for a user, not for a log. */
		FString Error;

		/** Root everything was written under. */
		FString OutputDir;

		/** MRG render-layer branches an output node was spliced into, in graph order. */
		TArray<FString> BranchNames;

		/**
		 * Every file MRG reports having written, keyed by branch -- one entry for a video, many for a
		 * frame sequence.
		 *
		 * Taken from `FMoviePipelineOutputData`, which the pipeline fills as it writes, rather than by
		 * listing the output directory afterwards. Scanning was what the PNG path did and it was only
		 * ever nearly right: it counted every .png under a branch directory, so a re-render into a
		 * non-empty directory silently adopted the previous run's frames, and a format that writes one
		 * file has nothing to count. Asking the renderer what it wrote has neither problem.
		 */
		TMap<FString, TArray<FString>> FilesByBranch;

		/** The sequence's display rate, which is the frame rate of everything written. */
		float Fps = 24.f;

		/**
		 * Captures each branch was statically expected to produce, evaluated on the exact
		 * config that rendered (variables applied). Empty when flattening failed; consumers
		 * degrade to branch-level attribution.
		 */
		TMap<FString, FExpectedBranchCaptures> ExpectedCaptures;

		FString SequenceName;
	};

	/**
	 * Render a level sequence through the configured MRG preset, and report where the frames landed.
	 *
	 * Asynchronous and QUEUED: it returns immediately, and the work may not start until renders already
	 * in flight have finished (see EnqueueRender -- MRG cannot run two at once, and duplicating a config
	 * while a previous one is live crashes). `OnComplete` runs on the game thread, exactly once, for
	 * both success and failure.
	 *
	 * `Params` is the same JSON object the MCP tools accept -- PresetPath, Variables, Resolution,
	 * ViewportLookFlags -- so a caller that has one passes it straight through, and a caller that does
	 * not passes null and gets the preset's own settings. Left as JSON rather than turned into a struct
	 * because it is genuinely open-ended: MRG variable overrides are whatever the preset declares, which
	 * is not knowable here.
	 *
	 * `FocusedSubSection` is the sub-section Sequencer is drilled into when the caller renders "the
	 * open sequence" (see GetFocusedSubSection): only shots inside it render. It must be a section of
	 * SequenceToRender's own hierarchy (pointer identity).
	 *
	 * `TransientKeepAlive` roots a sequence that exists only in memory (a camera override, or a
	 * generated A-to-B move) for the render's lifetime, since the job holds it by soft path.
	 * `ExtraKeepAlive` does the same for anything else the caller needs rooted for the duration -- the
	 * reposition path passes a Level Snapshot, whose transient World Partition world must outlive the
	 * render. Typed as a plain UObject deliberately: the render only has to keep it ALIVE, and naming
	 * the concrete class here would have made this module depend on the LevelSnapshots plugin to hold a
	 * pointer it never dereferences. That dependency is not free -- it is a plugin a host project may
	 * not enable, and the module then fails to load entirely rather than degrading.
	 */
	/**
	 * The output node a format wants, configured and ready to splice into a branch.
	 *
	 * Named and exported rather than left inline in the render, because it is the part of the format
	 * choice worth ASSERTING: which class gets spliced, and whether its filename format came out right.
	 * Neither encoder can be linked against (see the impl), so both are resolved by script path and
	 * configured through reflection -- exactly the kind of code that compiles perfectly and silently
	 * does nothing when a class is renamed upstream. A test that renders nothing can still catch that.
	 *
	 * Null when the format's node class is unavailable, which the caller reports as "could not splice
	 * output nodes into any branch" rather than rendering to nowhere.
	 */
	UNREALCANVASRENDER_API UMovieGraphNode* MakeOutputNodeForFormat(
		UMovieGraphConfig& Config, ESequenceRenderFormat Format, FName BranchLabel);

	UNREALCANVASRENDER_API void RenderSequenceAsync(
		ULevelSequence* SequenceToRender,
		TStrongObjectPtr<ULevelSequence> TransientKeepAlive,
		const FString& SequenceName,
		float CameraAspect,
		const TSharedPtr<FJsonObject>& Params,
		TSharedPtr<FRenderTicket> Ticket,
		TFunction<void(const FSequenceRenderOutcome&)> OnComplete,
		ESequenceRenderFormat Format = ESequenceRenderFormat::PngFrames,
		int32 WarmUpFrames = 0,
		TStrongObjectPtr<UObject> ExtraKeepAlive = TStrongObjectPtr<UObject>(),
		UMovieSceneSubSection* FocusedSubSection = nullptr);
}
