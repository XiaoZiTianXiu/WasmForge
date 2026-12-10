// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DynamicWindDebugView.h"

#include "DynamicWindProvider.h"
#include "DynamicWindLog.h"

#include "GlobalShader.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphResources.h"
#include "RenderGraphUtils.h"
#include "ScreenPass.h"
#include "SceneView.h"
#include "SceneInterface.h"
#include "ScenePrivate.h"
#include "PostProcess/PostProcessing.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "PipelineStateCache.h"
#include "CommonRenderResources.h"
#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "HAL/IConsoleManager.h"

#if UE_ENABLE_DEBUG_DRAWING

namespace DynamicWindDebug
{
	// ── Force-field arrows ─ DynamicWind.Debug.Arrow.* ───────────────────────────────────────────
	static TAutoConsoleVariable<bool> CVarArrowEnable(
		TEXT("DynamicWind.Debug.Arrow.Enable"), false,
		TEXT("Draw a world-space arrow at each grid node inside the force volumes, along the summed radial force field."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<int32> CVarArrowMode(
		TEXT("DynamicWind.Debug.Arrow.Mode"), 0,
		TEXT("Force debug mode: 0 = field arrows, 1 = propagation history samples, 2 = pairing cull volumes (see DynamicWind.Debug.CullVolumes)."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<int32> CVarCullVolumes(
		TEXT("DynamicWind.Debug.CullVolumes"), 0,
		TEXT("Draw the volumes the GPU cull tests. 0 = off, 1 = pairing volumes (orange: chunk cull and force pairing, ")
		TEXT("including propagated history), 2 = promotion volumes (green: which instances may claim a track), 3 = both."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<bool> CVarForceHistoryEnable(
		TEXT("DynamicWind.Debug.ForceHistory.Enable"), false,
		TEXT("Enable the on-screen force-history graphs and optional world-space history overlay."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<int32> CVarForceHistoryMode(
		TEXT("DynamicWind.Debug.ForceHistory.Mode"), 1,
		TEXT("Force-history graph mode: 1 = velocity magnitude + strength, 2 = mode 1 plus XYZ velocity traces."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<bool> CVarForceHistoryWorldOverlay(
		TEXT("DynamicWind.Debug.ForceHistory.WorldOverlay"), true,
		TEXT("Draw world-space propagation-history volumes while ForceHistory is enabled."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarForceHistoryVelocityRange(
		TEXT("DynamicWind.Debug.ForceHistory.VelocityRange"), 50.0f,
		TEXT("Signed source-velocity graph range in metres per second."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarForceHistoryStrengthRange(
		TEXT("DynamicWind.Debug.ForceHistory.StrengthRange"), 1000.0f,
		TEXT("Signed effective-strength graph range in pascals."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarArrowCellSize(
		TEXT("DynamicWind.Debug.Arrow.CellSize"), 200.0f,
		TEXT("World-space spacing (cm) between arrow grid nodes. Default 200 (2 metres)."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarArrowScale(
		TEXT("DynamicWind.Debug.Arrow.Scale"), 80.0f,
		TEXT("World-space length (cm) of a full-magnitude force arrow; length scales with speed over 0..MaxSpeed."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<bool> CVarVolumeArrowEnable(
		TEXT("DynamicWind.Debug.VolumeArrow.Enable"), false,
		TEXT("Draw an arrow at each texel of every registered external wind volume, along the stored velocity."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<int32> CVarVolumeArrowStride(
		TEXT("DynamicWind.Debug.VolumeArrow.Stride"), 1,
		TEXT("Draw every Nth texel per axis. 1 shows every texel; raise it to thin out dense volumes "
		     "(arrow count falls with the cube of this). The volume's own resolution sets the spacing, "
		     "which is why there is no CellSize here."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarVolumeArrowScale(
		TEXT("DynamicWind.Debug.VolumeArrow.Scale"), 50.0f,
		TEXT("World-space length (cm) of a full-magnitude volume arrow. Separate from Arrow.Scale because "
		     "texel spacing is usually much tighter than the force-arrow grid."),
		ECVF_RenderThreadSafe);


	// Shared by both arrow sources: the force field and the volume texels are both in m/s, so one ceiling
	// makes the two overlay comparably instead of each having its own scale.
	static TAutoConsoleVariable<float> CVarArrowMaxSpeed(
		TEXT("DynamicWind.Debug.Arrow.MaxSpeed"), 20.0f,
		TEXT("Wind speed (m/s) mapped to full arrow length and the top of the turbo colour gradient. "
		     "Applies to both Arrow.Enable and VolumeArrow.Enable."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarArrowMinSpeed(
		TEXT("DynamicWind.Debug.Arrow.MinSpeed"), 0.05f,
		TEXT("Arrows below this speed (m/s) are skipped, so still air does not fill the view with stubs. "
		     "Applies to both arrow sources."),
		ECVF_RenderThreadSafe);

	// Arrows are emitted only inside the force volumes (snapped to world-grid nodes), so there is no grid
	// extent. This caps the total node count as a safety valve against a tiny cell size over a huge radius.
	static constexpr int32 MaxArrows = 262144;

	// ── Instance rings ─ DynamicWind.Debug.Ring.* ────────────────────────────────────────────────
	static TAutoConsoleVariable<bool> CVarRingEnable(
		TEXT("DynamicWind.Debug.Ring.Enable"), false,
		TEXT("Draw a ring at the base of every live per-instance track slot, coloured by lifecycle (driven / coasting / fading)."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarRingRadius(
		TEXT("DynamicWind.Debug.Ring.Radius"), 100.0f,
		TEXT("Radius (cm) of the ring drawn at the base of each live per-instance track slot."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<int32> CVarRingSegments(
		TEXT("DynamicWind.Debug.Ring.Segments"), 24,
		TEXT("Number of line segments used to approximate every ring and disc this view draws."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarRingActiveSeconds(
		TEXT("DynamicWind.Debug.Ring.ActiveSeconds"), 0.05f,
		TEXT("A ring is drawn as actively driven (instance colour) if it was force-driven within this many seconds; ")
		TEXT("beyond that it is coasting through the grace window (transitioning colour) until the fade flag flips it to the decay colour."),
		ECVF_RenderThreadSafe);

	// --- Instance state - DynamicWind.Debug.InstanceState.* ---
	static TAutoConsoleVariable<bool> CVarInstanceStateEnable(
		TEXT("DynamicWind.Debug.InstanceState"), false,
		TEXT("Draw a cross at every instance the cull or reconcile touched this frame, coloured by outcome: grey = rejected ")
		TEXT("by the deforming hint, orange = pairing only, red = promotable but the pool was full, magenta = promotable ")
		TEXT("but the hash insert failed, white = owns a track, yellow = evicted by a pool trim. Switches the pipeline ")
		TEXT("passes to their debug permutations."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarInstanceStateSize(
		TEXT("DynamicWind.Debug.InstanceState.Size"), 60.0f,
		TEXT("Half-length (cm) of each arm of the instance-state cross, drawn at the instance's bounds centre."),
		ECVF_RenderThreadSafe);

	// --- Occupancy - DynamicWind.Debug.Occupancy.* ---
	static TAutoConsoleVariable<bool> CVarOccupancyEnable(
		TEXT("DynamicWind.Debug.Occupancy.Enable"), false,
		TEXT("Draw every occupied cell of an external volume's packed occupancy bitmask as a wireframe box. "
		     "This is the same buffer the promotion cull tests, unpacked bit by bit, so one box is one set "
		     "bit: what you see is what wakes instances."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<int32> CVarOccupancyMaxCells(
		TEXT("DynamicWind.Debug.Occupancy.MaxCells"), 2097152,
		TEXT("Safety cap on cells submitted to the all-cells occupancy view. Cells are visited in x, then y, "
		     "then z order, so hitting this cap does not thin the view out evenly -- it cuts everything above "
		     "a z height. The default covers a 128-cubed volume at level 0; a truncated draw is logged."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarOccupancyCellScale(
		TEXT("DynamicWind.Debug.Occupancy.CellScale"), 0.9f,
		TEXT("Multiplier on occupied-cell box size in the all-cells occupancy view. Below 1 each box is "
		     "inset inside its own cell, which is what makes individual cells readable: at exactly 1.0 "
		     "neighbouring cells share their edges, so a solid block of cells draws the same silhouette as "
		     "one box of the next level up and the mask looks coarser than it is."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<int32> CVarOccupancyVolume(
		TEXT("DynamicWind.Debug.Occupancy.Volume"), 0,
		TEXT("Index of the registered external volume to draw. Clamped to the number registered."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<int32> CVarOccupancyLevel(
		TEXT("DynamicWind.Debug.Occupancy.Level"), 0,
		TEXT("Pyramid level to draw. 0 is the thresholded mask; each level above is the conservative OR of "
		     "its eight children, so cells double in size per level and coverage only ever grows. Compare a "
		     "level against 0 to see how much the cull over-promotes at that primitive size."),
		ECVF_RenderThreadSafe);

	// ── Bone oscillators ─ DynamicWind.Debug.Bone.* ──────────────────────────────────────────────
	static TAutoConsoleVariable<bool> CVarBoneEnable(
		TEXT("DynamicWind.Debug.Bone.Enable"), false,
		TEXT("Draw per-bone oscillator state for the first N active instances: a sway vector per bone and a flutter-amplitude disc at its tip."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<int32> CVarBoneInstanceCount(
		TEXT("DynamicWind.Debug.Bone.InstanceCount"), 16,
		TEXT("How many active (promoted) instances to draw bone oscillators for, sampled stably across the track-slot pool."),
		ECVF_RenderThreadSafe);

	static constexpr int32 MaxBoneInstances = 1024;

	static TAutoConsoleVariable<float> CVarBoneSwayScale(
		TEXT("DynamicWind.Debug.Bone.SwayScale"), 100.0f,
		TEXT("Sway: world length (cm) drawn per radian of applied segment bend angle (curvature times segment length)."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarBoneFlutterScale(
		TEXT("DynamicWind.Debug.Bone.FlutterScale"), 100.0f,
		TEXT("Flutter: disc radius (cm) drawn per radian of applied segment flutter angle (curvature times segment length)."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarBoneThreshold(
		TEXT("DynamicWind.Debug.Bone.Threshold"), 0.01f,
		TEXT("Magnitude filter: hide bones whose curvature (radians per metre) is below this."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarBoneClampThreshold(
		TEXT("DynamicWind.Debug.Bone.ClampThreshold"), 0.98f,
		TEXT("Fraction of the mode's enforced bend limit at/above which a hard-clamped mode is drawn in the clamp colour (red). Exact for ")
		TEXT("flutter (always hard-clamped) and rigid/hard-clamp sway bones; soft-limited sway bones never clamp."),
		ECVF_RenderThreadSafe);

	// -- Body property rings - DynamicWind.Debug.Body.* -------------------------------------------
	static TAutoConsoleVariable<bool> CVarBodyEnable(
		TEXT("DynamicWind.Debug.Body.Enable"), false,
		TEXT("Master switch for the per-bone body gizmos (section / area / mass rings and the ")
		TEXT("frequency heat ring). Nothing in the Body group draws unless this is on; SectionRing is on ")
		TEXT("by default so this alone gives you the structural cross-section."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<bool> CVarSectionRingEnable(
		TEXT("DynamicWind.Debug.Body.SectionRing"), true,
		TEXT("Draw a ring at each joint sized by the analyzer's base-mesh cross-section radius, at true ")
		TEXT("scale. A gap means that bone's base-mesh cluster integrated no volume."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarSectionRingScale(
		TEXT("DynamicWind.Debug.Body.SectionRingScale"), 1.0f,
		TEXT("Multiplier on the drawn cross-section radius. 1 = true size, matching the base mesh's woody ")
		TEXT("section. Raise to exaggerate thin tips, or to read against the foliage silhouette."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarBodyMinRadius(
		TEXT("DynamicWind.Debug.Body.MinRadius"), 0.5f,
		TEXT("Floor (cm) on the section, area and mass rings. Tip radii reach well under a ")
		TEXT("millimetre, so without this they are sub-pixel on a tall asset. The frequency-heat ring is ")
		TEXT("not a measurement and uses FrequencyHeatMinRadius instead."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<bool> CVarAreaRingEnable(
		TEXT("DynamicWind.Debug.Body.AreaRing"), false,
		TEXT("Draw a disc at each joint whose AREA equals the bone's drag area -- its own by default, or ")
		TEXT("its outboard subtree's when Body.UseAggregate is set. Read it against the joint ring: the ")
		TEXT("gap between them is how much sail the bone carries per unit wood."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarAreaRingScale(
		TEXT("DynamicWind.Debug.Body.AreaRingScale"), 1.0f,
		TEXT("Multiplier on the equivalent-area disc radius. 1 = true size."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<bool> CVarMassRingEnable(
		TEXT("DynamicWind.Debug.Body.MassRing"), false,
		TEXT("Draw a ring at the bone's centre of mass, at true scale: the radius of a sphere of that mass ")
		TEXT("at the asset's bake density. Own mass by default, or the outboard subtree's when ")
		TEXT("Body.UseAggregate is set. Position shows where the weight sits; size is directly comparable ")
		TEXT("to the section and area rings."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarMassRingScale(
		TEXT("DynamicWind.Debug.Body.MassRingScale"), 1.0f,
		TEXT("Multiplier on the mass-equivalent sphere radius. 1 = true size."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<bool> CVarFreqHeatEnable(
		TEXT("DynamicWind.Debug.Body.FrequencyHeat"), false,
		TEXT("Colour each bone by the frequency it actually runs at, using the same Turbo ramp as the force ")
		TEXT("arrows: cold at FrequencyHeatMin, hot at FrequencyHeatMax. The ring follows the structural ")
		TEXT("section so the skeleton reads as a heat map. Bones outside the window saturate rather than ")
		TEXT("disappear, so an all-one-colour tree means the window is too narrow."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarFreqHeatMin(
		TEXT("DynamicWind.Debug.Body.FrequencyHeatMin"), 0.5f,
		TEXT("Frequency (Hz) mapped to the cold end of the heat ramp."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarFreqHeatMax(
		TEXT("DynamicWind.Debug.Body.FrequencyHeatMax"), 9.0f,
		TEXT("Frequency (Hz) mapped to the hot end of the heat ramp."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarFreqHeatScale(
		TEXT("DynamicWind.Debug.Body.FrequencyHeatScale"), 4.0f,
		TEXT("Multiplier on the heat ring radius. Exaggerated by default so the colour is readable; raise ")
		TEXT("it on a big asset, lower it towards 1 to compare the rings against real section widths."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarFreqHeatMinRadius(
		TEXT("DynamicWind.Debug.Body.FrequencyHeatMinRadius"), 5.0f,
		TEXT("Floor (cm) on the heat ring radius. Tips are a couple of millimetres wide, so without this ")
		TEXT("the fastest bones on the tree are the ones you cannot see."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<bool> CVarSettleHeatEnable(
		TEXT("DynamicWind.Debug.Body.SettleHeat"), false,
		TEXT("Colour each bone by the settling time it resolved to. Hot is the SHORT end, matching ")
		TEXT("FrequencyHeat where hot is also fast, so with a uniform damping ratio the two maps agree and ")
		TEXT("anywhere they diverge Zeta is drifting (Zeta = 3/(2*pi*f*Settle)). Uniform colour across bones ")
		TEXT("of visibly different length means a clamp is flattening the ramp."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarSettleHeatMin(
		TEXT("DynamicWind.Debug.Body.SettleHeatMin"), 0.25f,
		TEXT("Shortest settling time (s) in the window; the hot end of the ramp."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarSettleHeatMax(
		TEXT("DynamicWind.Debug.Body.SettleHeatMax"), 4.0f,
		TEXT("Longest settling time (s) in the window; the cold end of the ramp."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarSettleHeatScale(
		TEXT("DynamicWind.Debug.Body.SettleHeatScale"), 4.0f,
		TEXT("Multiplier on the settle heat ring radius, as with FrequencyHeatScale."),
		ECVF_RenderThreadSafe);

	static TAutoConsoleVariable<float> CVarSettleHeatMinRadius(
		TEXT("DynamicWind.Debug.Body.SettleHeatMinRadius"), 5.0f,
		TEXT("Floor (cm) on the settle heat ring radius."),
		ECVF_RenderThreadSafe);
}

bool IsDynamicWindDebugOccupancyViewEnabled()
{
	return DynamicWindDebug::CVarOccupancyEnable.GetValueOnRenderThread();
}

bool IsDynamicWindDebugInstanceStateViewEnabled()
{
	return DynamicWindDebug::CVarInstanceStateEnable.GetValueOnRenderThread();
}

// Debug view shaders stay out of cooks built with DynamicWind.CompileDebugShaders=0; see SubscribeToPostProcessingPass.
static bool ShouldCompileDynamicWindDebugViewShader(const FGlobalShaderPermutationParameters& Parameters)
{
	return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM6) && ShouldCompileDynamicWindDebugShaders();
}

class FDynamicWindDebugArrowVS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDynamicWindDebugArrowVS);
	SHADER_USE_PARAMETER_STRUCT(FDynamicWindDebugArrowVS, FGlobalShader);

	// Sources the arrow grid from an external velocity volume's texels rather than the analytical force field.
	class FVolumeSourceDim : SHADER_PERMUTATION_BOOL("DYNAMIC_WIND_DEBUG_ARROW_VOLUME");
	using FPermutationDomain = TShaderPermutationDomain<FVolumeSourceDim>;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return ShouldCompileDynamicWindDebugViewShader(Parameters);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("USE_GLOBAL_GPU_SCENE_DATA"), 1);
		OutEnvironment.SetDefine(TEXT("VF_SUPPORTS_PRIMITIVE_SCENE_DATA"), 1);
		OutEnvironment.CompilerFlags.Add(CFLAG_HLSL2021);
	}

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<UE::HLSL::FDynamicWindForce>, Forces)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FVector4f>, ArrowPositions)
		SHADER_PARAMETER(uint32, NumForces)
		SHADER_PARAMETER(uint32, NumArrows)
		SHADER_PARAMETER(float, ArrowScale)
		SHADER_PARAMETER(float, ArrowMaxSpeed)
		SHADER_PARAMETER(float, ArrowMinSpeed)
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture3D<float4>, ArrowVolumeTexture)
		SHADER_PARAMETER(FMatrix44f, ArrowVolumeUVToWorld)
		SHADER_PARAMETER(FUintVector3, ArrowVolumeResolution)
		SHADER_PARAMETER(FUintVector3, ArrowVolumeSampleCounts)
		SHADER_PARAMETER(uint32, ArrowVolumeStride)
		SHADER_PARAMETER(float, ArrowVolumeVelocityToMeters)
	END_SHADER_PARAMETER_STRUCT()
};

class FDynamicWindDebugForceLineVS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDynamicWindDebugForceLineVS);
	SHADER_USE_PARAMETER_STRUCT(FDynamicWindDebugForceLineVS, FGlobalShader);

	class FScreenSpaceDim : SHADER_PERMUTATION_BOOL("DYNAMIC_WIND_DEBUG_SCREEN_SPACE");
	using FPermutationDomain = TShaderPermutationDomain<FScreenSpaceDim>;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return ShouldCompileDynamicWindDebugViewShader(Parameters);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("USE_GLOBAL_GPU_SCENE_DATA"), 1);
		OutEnvironment.SetDefine(TEXT("VF_SUPPORTS_PRIMITIVE_SCENE_DATA"), 1);
		OutEnvironment.CompilerFlags.Add(CFLAG_HLSL2021);
	}

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FVector4f>, ForceDebugLineVertices)
		SHADER_PARAMETER(uint32, ForceDebugLineVertexCount)
		SHADER_PARAMETER(FVector2f, ForceDebugViewportSize)
	END_SHADER_PARAMETER_STRUCT()
};

class FDynamicWindDebugRingVS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDynamicWindDebugRingVS);
	SHADER_USE_PARAMETER_STRUCT(FDynamicWindDebugRingVS, FGlobalShader);

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return ShouldCompileDynamicWindDebugViewShader(Parameters);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("USE_GLOBAL_GPU_SCENE_DATA"), 1);
		OutEnvironment.SetDefine(TEXT("VF_SUPPORTS_PRIMITIVE_SCENE_DATA"), 1);
		OutEnvironment.CompilerFlags.Add(CFLAG_HLSL2021);
	}

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER_STRUCT_INCLUDE(FGPUSceneResourceParameters, GPUScene)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<UE::HLSL::FDynamicWindTrackSlot>, TrackSlots)
		SHADER_PARAMETER(uint32, NumTrackSlots)
		SHADER_PARAMETER(uint32, RingSegments)
		SHADER_PARAMETER(float, RingRadius)
		SHADER_PARAMETER(float, ActiveSeconds)
		SHADER_PARAMETER(FVector3f, InstanceColor)
		SHADER_PARAMETER(FVector3f, DecayColor)
		SHADER_PARAMETER(FVector3f, TransitioningColor)
	END_SHADER_PARAMETER_STRUCT()
};

class FDynamicWindDebugColorPS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDynamicWindDebugColorPS);
	SHADER_USE_PARAMETER_STRUCT(FDynamicWindDebugColorPS, FGlobalShader);

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return ShouldCompileDynamicWindDebugViewShader(Parameters);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("USE_GLOBAL_GPU_SCENE_DATA"), 1);
		OutEnvironment.SetDefine(TEXT("VF_SUPPORTS_PRIMITIVE_SCENE_DATA"), 1);
		OutEnvironment.CompilerFlags.Add(CFLAG_HLSL2021);
	}

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()
};

BEGIN_SHADER_PARAMETER_STRUCT(FDynamicWindDebugArrowPassParameters, )
	SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicWindDebugArrowVS::FParameters, VS)
	SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicWindDebugColorPS::FParameters, PS)
END_SHADER_PARAMETER_STRUCT()

BEGIN_SHADER_PARAMETER_STRUCT(FDynamicWindDebugForceLinePassParameters, )
	SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicWindDebugForceLineVS::FParameters, VS)
	SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicWindDebugColorPS::FParameters, PS)
END_SHADER_PARAMETER_STRUCT()

class FDynamicWindDebugInstanceStateVS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDynamicWindDebugInstanceStateVS);
	SHADER_USE_PARAMETER_STRUCT(FDynamicWindDebugInstanceStateVS, FGlobalShader);

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return ShouldCompileDynamicWindDebugViewShader(Parameters);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("USE_GLOBAL_GPU_SCENE_DATA"), 1);
		OutEnvironment.SetDefine(TEXT("VF_SUPPORTS_PRIMITIVE_SCENE_DATA"), 1);
		OutEnvironment.CompilerFlags.Add(CFLAG_HLSL2021);
	}

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER_STRUCT_INCLUDE(FGPUSceneResourceParameters, GPUScene)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint2>, InstanceStates)
		SHADER_PARAMETER(uint32, NumInstanceStates)
		SHADER_PARAMETER(float, InstanceStateSize)
	END_SHADER_PARAMETER_STRUCT()
};

BEGIN_SHADER_PARAMETER_STRUCT(FDynamicWindDebugInstanceStatePassParameters, )
	SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicWindDebugInstanceStateVS::FParameters, VS)
	SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicWindDebugColorPS::FParameters, PS)
END_SHADER_PARAMETER_STRUCT()

BEGIN_SHADER_PARAMETER_STRUCT(FDynamicWindDebugRingPassParameters, )
	SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicWindDebugRingVS::FParameters, VS)
	SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicWindDebugColorPS::FParameters, PS)
END_SHADER_PARAMETER_STRUCT()

// Both arrow sources draw the same way: a line list of three segments per arrow, no depth test, with the
// vertex shader generating every position. Only where the field comes from differs.
static void AddDynamicWindDebugArrowPass(
	FRDGBuilder& GraphBuilder,
	FRDGEventName&& PassName,
	TShaderMapRef<FDynamicWindDebugArrowVS> VertexShader,
	TShaderMapRef<FDynamicWindDebugColorPS> PixelShader,
	FDynamicWindDebugArrowPassParameters* PassParameters,
	FIntRect ViewRect,
	uint32 NumArrows)
{
	GraphBuilder.AddPass(
		MoveTemp(PassName),
		PassParameters,
		ERDGPassFlags::Raster,
		[VertexShader, PixelShader, PassParameters, ViewRect, NumArrows](FRDGAsyncTask, FRHICommandList& RHICmdList)
		{
			FGraphicsPipelineStateInitializer GraphicsPSOInit;
			RHICmdList.ApplyCachedRenderTargets(GraphicsPSOInit);
			RHICmdList.SetViewport(ViewRect.Min.X, ViewRect.Min.Y, 0.0f, ViewRect.Max.X, ViewRect.Max.Y, 1.0f);

			GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
			GraphicsPSOInit.BlendState = TStaticBlendState<>::GetRHI();
			GraphicsPSOInit.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
			GraphicsPSOInit.PrimitiveType = PT_LineList;
			GraphicsPSOInit.BoundShaderState.VertexDeclarationRHI = GEmptyVertexDeclaration.VertexDeclarationRHI;
			GraphicsPSOInit.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
			GraphicsPSOInit.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();

			SetGraphicsPipelineState(RHICmdList, GraphicsPSOInit, 0);

			SetShaderParameters(RHICmdList, VertexShader, VertexShader.GetVertexShader(), PassParameters->VS);
			SetShaderParameters(RHICmdList, PixelShader, PixelShader.GetPixelShader(), PassParameters->PS);

			// Three line segments (shaft + two head barbs) per arrow.
			RHICmdList.DrawPrimitive(0, NumArrows * 3u, 1);
		});
}

static void AddDynamicWindDebugForceLinePass(
	FRDGBuilder& GraphBuilder,
	const FSceneView& View,
	const FScreenPassRenderTarget& Output,
	TConstArrayView<FVector4f> Vertices,
	bool bScreenSpace = false)
{
	if (Vertices.IsEmpty())
	{
		return;
	}

	FRDGBufferRef VertexBuffer = CreateStructuredBuffer(
		GraphBuilder, TEXT("DynamicWind.Debug.ForceLines"), Vertices);
	FDynamicWindDebugForceLinePassParameters* PassParameters = GraphBuilder.AllocParameters<FDynamicWindDebugForceLinePassParameters>();
	PassParameters->VS.View = View.ViewUniformBuffer;
	PassParameters->VS.ForceDebugLineVertices = GraphBuilder.CreateSRV(VertexBuffer);
	PassParameters->VS.ForceDebugLineVertexCount = uint32(Vertices.Num());
	PassParameters->VS.ForceDebugViewportSize = FVector2f(Output.ViewRect.Width(), Output.ViewRect.Height());
	PassParameters->PS.RenderTargets[0] = Output.GetRenderTargetBinding();

	FDynamicWindDebugForceLineVS::FPermutationDomain PermutationVector;
	PermutationVector.Set<FDynamicWindDebugForceLineVS::FScreenSpaceDim>(bScreenSpace);
	TShaderMapRef<FDynamicWindDebugForceLineVS> VertexShader(GetGlobalShaderMap(View.GetShaderPlatform()), PermutationVector);
	TShaderMapRef<FDynamicWindDebugColorPS> PixelShader(GetGlobalShaderMap(View.GetShaderPlatform()));
	if (VertexShader.IsNull() || PixelShader.IsNull())
	{
		return;
	}

	GraphBuilder.AddPass(
		RDG_EVENT_NAME("DynamicWindDebugForceDiagnostics"), PassParameters, ERDGPassFlags::Raster,
		[VertexShader, PixelShader, PassParameters, ViewRect = Output.ViewRect](FRDGAsyncTask, FRHICommandList& RHICmdList)
		{
			FGraphicsPipelineStateInitializer GraphicsPSOInit;
			RHICmdList.ApplyCachedRenderTargets(GraphicsPSOInit);
			RHICmdList.SetViewport(ViewRect.Min.X, ViewRect.Min.Y, 0.0f, ViewRect.Max.X, ViewRect.Max.Y, 1.0f);
			GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
			GraphicsPSOInit.BlendState = TStaticBlendState<>::GetRHI();
			GraphicsPSOInit.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
			GraphicsPSOInit.PrimitiveType = PT_LineList;
			GraphicsPSOInit.BoundShaderState.VertexDeclarationRHI = GEmptyVertexDeclaration.VertexDeclarationRHI;
			GraphicsPSOInit.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
			GraphicsPSOInit.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();
			SetGraphicsPipelineState(RHICmdList, GraphicsPSOInit, 0);
			SetShaderParameters(RHICmdList, VertexShader, VertexShader.GetVertexShader(), PassParameters->VS);
			SetShaderParameters(RHICmdList, PixelShader, PixelShader.GetPixelShader(), PassParameters->PS);
			RHICmdList.DrawPrimitive(0, PassParameters->VS.ForceDebugLineVertexCount / 2u, 1);
		});
}

IMPLEMENT_GLOBAL_SHADER(FDynamicWindDebugArrowVS, "/Plugin/DynamicWind/DynamicWindDebugView.usf", "DebugArrowVS", SF_Vertex);
IMPLEMENT_GLOBAL_SHADER(FDynamicWindDebugForceLineVS, "/Plugin/DynamicWind/DynamicWindDebugView.usf", "ForceDebugLineVS", SF_Vertex);
IMPLEMENT_GLOBAL_SHADER(FDynamicWindDebugRingVS, "/Plugin/DynamicWind/DynamicWindDebugView.usf", "DebugRingVS", SF_Vertex);
IMPLEMENT_GLOBAL_SHADER(FDynamicWindDebugInstanceStateVS, "/Plugin/DynamicWind/DynamicWindDebugView.usf", "DebugInstanceStateVS", SF_Vertex);
IMPLEMENT_GLOBAL_SHADER(FDynamicWindDebugColorPS, "/Plugin/DynamicWind/DynamicWindDebugView.usf", "DebugColorPS", SF_Pixel);

// --- Occupancy volume ---------------------------------------------------------------------------

class FDynamicWindDebugOccupancyVolumeVS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDynamicWindDebugOccupancyVolumeVS);
	SHADER_USE_PARAMETER_STRUCT(FDynamicWindDebugOccupancyVolumeVS, FGlobalShader);

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return ShouldCompileDynamicWindDebugViewShader(Parameters);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("USE_GLOBAL_GPU_SCENE_DATA"), 1);
		OutEnvironment.SetDefine(TEXT("VF_SUPPORTS_PRIMITIVE_SCENE_DATA"), 1);
		OutEnvironment.CompilerFlags.Add(CFLAG_HLSL2021);
	}

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER(FMatrix44f, OccupancyVolumeUVToWorld)
		SHADER_PARAMETER(FUintVector3, OccupancyVolumeResolution)
		SHADER_PARAMETER(FUintVector3, OccupancyLevelResolution)
		SHADER_PARAMETER(FUintVector3, OccupancyBlockDimensions)
		SHADER_PARAMETER(uint32, OccupancyLevelOffset)
		SHADER_PARAMETER(uint32, OccupancyLevel)
		SHADER_PARAMETER(float, OccupancyLevelFraction)
		SHADER_PARAMETER(uint32, OccupancyNumCells)
		SHADER_PARAMETER(float, OccupancyCellScale)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, OccupancyBits)
	END_SHADER_PARAMETER_STRUCT()
};

BEGIN_SHADER_PARAMETER_STRUCT(FDynamicWindDebugOccupancyVolumePassParameters, )
	SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicWindDebugOccupancyVolumeVS::FParameters, VS)
	SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicWindDebugColorPS::FParameters, PS)
END_SHADER_PARAMETER_STRUCT()

IMPLEMENT_GLOBAL_SHADER(FDynamicWindDebugOccupancyVolumeVS, "/Plugin/DynamicWind/DynamicWindDebugView.usf", "OccupancyVolumeVS", SF_Vertex);

// --- Bone oscillator focus visualization ---------------------------------------------------------

class FDynamicWindFocusCollectCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDynamicWindFocusCollectCS);
	SHADER_USE_PARAMETER_STRUCT(FDynamicWindFocusCollectCS, FGlobalShader);

	// Single-thread dispatch (see FocusCollectCS in the .usf) -- a deterministic, exact scan, not a
	// per-slot parallel pass, so there is no thread-group size to tune here.

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return ShouldCompileDynamicWindDebugViewShader(Parameters);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		// Defines needed so the shared file (which references GetInstanceSceneData elsewhere) parses;
		// this entry does not itself touch GPUScene.
		OutEnvironment.SetDefine(TEXT("USE_GLOBAL_GPU_SCENE_DATA"), 1);
		OutEnvironment.SetDefine(TEXT("VF_SUPPORTS_PRIMITIVE_SCENE_DATA"), 1);
		OutEnvironment.CompilerFlags.Add(CFLAG_HLSL2021);
	}

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<UE::HLSL::FDynamicWindTrackSlot>, TrackSlots)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, RWFocusSlotList)
		SHADER_PARAMETER(uint32, NumTrackSlots)
		SHADER_PARAMETER(uint32, FocusInstanceCount)
	END_SHADER_PARAMETER_STRUCT()
};

// All bone draw passes share this vertex parameter set; each reads the subset it needs, so any given
// pass leaves some bindings unused.
BEGIN_SHADER_PARAMETER_STRUCT(FDynamicWindFocusBoneVSParameters, )
	SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
	SHADER_PARAMETER_STRUCT_INCLUDE(FGPUSceneResourceParameters, GPUScene)
	SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<UE::HLSL::FDynamicWindTrackSlot>, TrackSlots)
	SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<UE::HLSL::FDynamicWindBendState>, BendStateBuffer)
	SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<UE::HLSL::FDynamicWindWorldState>, WorldStateBuffer)
	SHADER_PARAMETER_RDG_BUFFER_SRV(ByteAddressBuffer, BoneDataBuffer)
	SHADER_PARAMETER_RDG_BUFFER_SRV(ByteAddressBuffer, DebugBoneDataBuffer)
	SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, FocusSlotList)
	SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FUintVector2>, AssetBoneInfo)
	SHADER_PARAMETER(uint32, NumTrackSlots)
	SHADER_PARAMETER(uint32, NumAssetInfoEntries)
	SHADER_PARAMETER(uint32, FocusInstanceCount)
	SHADER_PARAMETER(uint32, FocusMaxNumBones)
	SHADER_PARAMETER(uint32, RingSegments)
	SHADER_PARAMETER(float, SwayScale)
	SHADER_PARAMETER(float, FlutterScale)
	SHADER_PARAMETER(float, OscillatorThreshold)
	SHADER_PARAMETER(float, ClampThreshold)
	SHADER_PARAMETER(float, SectionRingScale)
	SHADER_PARAMETER(float, BodyMinRadius)
	SHADER_PARAMETER(float, AreaRingScale)
	SHADER_PARAMETER(float, MassRingScale)
	SHADER_PARAMETER(float, FreqHeatMinHz)
	SHADER_PARAMETER(float, FreqHeatMaxHz)
	SHADER_PARAMETER(float, FreqHeatScale)
	SHADER_PARAMETER(float, FreqHeatMinRadius)
	SHADER_PARAMETER(float, SettleHeatMinSec)
	SHADER_PARAMETER(float, SettleHeatMaxSec)
	SHADER_PARAMETER(float, SettleHeatScale)
	SHADER_PARAMETER(float, SettleHeatMinRadius)
	SHADER_PARAMETER(FVector3f, SwayColor)
	SHADER_PARAMETER(FVector3f, FlutterColor)
	SHADER_PARAMETER(FVector3f, ClampColor)
	SHADER_PARAMETER(FVector3f, SectionRingColor)
	SHADER_PARAMETER(FVector3f, AreaRingColor)
	SHADER_PARAMETER(FVector3f, MassColor)
	SHADER_PARAMETER(uint32, FocusMode)
END_SHADER_PARAMETER_STRUCT()

// Every bone gizmo shares one vertex shader; FocusMode picks the gizmo per draw.
class FDynamicWindFocusBoneVS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDynamicWindFocusBoneVS);
	SHADER_USE_PARAMETER_STRUCT(FDynamicWindFocusBoneVS, FGlobalShader);

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return ShouldCompileDynamicWindDebugViewShader(Parameters);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("USE_GLOBAL_GPU_SCENE_DATA"), 1);
		OutEnvironment.SetDefine(TEXT("VF_SUPPORTS_PRIMITIVE_SCENE_DATA"), 1);
		OutEnvironment.CompilerFlags.Add(CFLAG_HLSL2021);
	}

	using FParameters = FDynamicWindFocusBoneVSParameters;
};

BEGIN_SHADER_PARAMETER_STRUCT(FDynamicWindFocusBonePassParameters, )
	SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicWindFocusBoneVSParameters, VS)
	SHADER_PARAMETER_STRUCT_INCLUDE(FDynamicWindDebugColorPS::FParameters, PS)
END_SHADER_PARAMETER_STRUCT()

IMPLEMENT_GLOBAL_SHADER(FDynamicWindFocusCollectCS, "/Plugin/DynamicWind/DynamicWindDebugView.usf", "FocusCollectCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FDynamicWindFocusBoneVS, "/Plugin/DynamicWind/DynamicWindDebugView.usf", "FocusBoneVS", SF_Vertex);

FDynamicWindDebugViewExtension::FDynamicWindDebugViewExtension(const FAutoRegister& AutoRegister)
	: FSceneViewExtensionBase(AutoRegister)
{
	EnginePreExitHandle = FCoreDelegates::OnEnginePreExit.AddLambda([]()
	{
		Instance = nullptr;
	});
}

FDynamicWindDebugViewExtension::~FDynamicWindDebugViewExtension()
{
	if (EnginePreExitHandle.IsValid())
	{
		FCoreDelegates::OnEnginePreExit.Remove(EnginePreExitHandle);
	}
}

void FDynamicWindDebugViewExtension::SubscribeToPostProcessingPass(EPostProcessingPass PassId, const FSceneView& View, FAfterPassCallbackDelegateArray& InOutPassCallbacks, bool bIsPassEnabled)
{
	if (PassId != EPostProcessingPass::VisualizeDepthOfField)
	{
		return;
	}

	if (DynamicWindDebug::CVarArrowEnable.GetValueOnAnyThread() || DynamicWindDebug::CVarRingEnable.GetValueOnAnyThread()
		|| DynamicWindDebug::CVarBoneEnable.GetValueOnAnyThread() || DynamicWindDebug::CVarBodyEnable.GetValueOnAnyThread()
		|| DynamicWindDebug::CVarVolumeArrowEnable.GetValueOnAnyThread()
		|| DynamicWindDebug::CVarOccupancyEnable.GetValueOnAnyThread()
		|| DynamicWindDebug::CVarForceHistoryEnable.GetValueOnAnyThread()
		|| DynamicWindDebug::CVarCullVolumes.GetValueOnAnyThread() != 0
		|| DynamicWindDebug::CVarInstanceStateEnable.GetValueOnAnyThread())
	{
		// Cooks built with DynamicWind.CompileDebugShaders=0 have none of the debug view shaders, and a missing
		// shader asserts on lookup. They share one gate and every draw uses the color pixel shader, so probe that.
		if (!GetGlobalShaderMap(View.GetShaderPlatform())->HasShader(&FDynamicWindDebugColorPS::GetStaticType(), 0))
		{
			return;
		}

		InOutPassCallbacks.Add(FAfterPassCallbackDelegate::CreateRaw(this, &FDynamicWindDebugViewExtension::PostProcessPass_RenderThread));
	}
}

FScreenPassTexture FDynamicWindDebugViewExtension::PostProcessPass_RenderThread(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& InOutInputs)
{
	FScreenPassTextureSlice SceneColorSlice = InOutInputs.GetInput(EPostProcessMaterialInput::SceneColor);
	check(SceneColorSlice.IsValid());

	FScreenPassTexture SceneColor(SceneColorSlice);
	FScreenPassRenderTarget Output = InOutInputs.OverrideOutput;

	if (!Output.IsValid())
	{
		Output = FScreenPassRenderTarget(SceneColor.Texture, SceneColor.ViewRect, View.GetOverwriteLoadAction());
	}
	else
	{
		AddDrawTexturePass(GraphBuilder, View, SceneColorSlice, Output);
	}

	if (View.Family == nullptr || View.Family->Scene == nullptr)
	{
		return MoveTemp(Output);
	}

	FDynamicWindTransformProvider* Provider = FDynamicWindTransformProvider::FindForScene(View.Family->Scene);
	if (Provider == nullptr)
	{
		return MoveTemp(Output);
	}

	const bool bArrowEnabled = DynamicWindDebug::CVarArrowEnable.GetValueOnRenderThread();
	const int32 ForceDebugMode = FMath::Clamp(DynamicWindDebug::CVarArrowMode.GetValueOnRenderThread(), 0, 2);
	const bool bForceHistoryEnabled = DynamicWindDebug::CVarForceHistoryEnable.GetValueOnRenderThread();
	const int32 ForceHistoryMode = FMath::Clamp(DynamicWindDebug::CVarForceHistoryMode.GetValueOnRenderThread(), 1, 2);
	if (bArrowEnabled && ForceDebugMode == 0)
	{
		RenderForceArrows(GraphBuilder, View, Output, *Provider);
	}

	const bool bDrawHistoryVolumes = (bArrowEnabled && ForceDebugMode == 1)
		|| (bForceHistoryEnabled && DynamicWindDebug::CVarForceHistoryWorldOverlay.GetValueOnRenderThread());
	if (bDrawHistoryVolumes)
	{
		RenderForceHistoryVolumes(GraphBuilder, View, Output, *Provider);
	}

	const int32 CullVolumeMode = FMath::Clamp(DynamicWindDebug::CVarCullVolumes.GetValueOnRenderThread(), 0, 3);
	const bool bDrawPairingVolumes = (CullVolumeMode & 1) != 0 || (bArrowEnabled && ForceDebugMode == 2);
	const bool bDrawPromotionVolumes = (CullVolumeMode & 2) != 0;
	if (bDrawPairingVolumes || bDrawPromotionVolumes)
	{
		RenderCullVolumes(GraphBuilder, View, Output, *Provider, bDrawPairingVolumes, bDrawPromotionVolumes);
	}
	if (bForceHistoryEnabled)
	{
		RenderForceHistoryGraphs(GraphBuilder, View, Output, *Provider, ForceHistoryMode);
	}

	if (DynamicWindDebug::CVarVolumeArrowEnable.GetValueOnRenderThread())
	{
		RenderVolumeArrows(GraphBuilder, View, Output, *Provider);
	}

	if (DynamicWindDebug::CVarOccupancyEnable.GetValueOnRenderThread())
	{
		RenderExternalOccupancyVolume(GraphBuilder, View, Output, *Provider);
	}

	if (DynamicWindDebug::CVarRingEnable.GetValueOnRenderThread())
	{
		RenderInstanceRings(GraphBuilder, View, Output, *Provider);
	}

	if (DynamicWindDebug::CVarInstanceStateEnable.GetValueOnRenderThread())
	{
		RenderInstanceStates(GraphBuilder, View, Output, *Provider);
	}

	// The bone view and the body rings share one slot collection and buffer setup, so a single entry
	// serves both. Body.Enable gates the whole ring family, so new rings need no change here.
	if (DynamicWindDebug::CVarBoneEnable.GetValueOnRenderThread() || DynamicWindDebug::CVarBodyEnable.GetValueOnRenderThread())
	{
		RenderFocusBoneGizmos(GraphBuilder, View, Output, *Provider);
	}

	return MoveTemp(Output);
}

void FDynamicWindDebugViewExtension::RenderForceArrows(FRDGBuilder& GraphBuilder, const FSceneView& View, const FScreenPassRenderTarget& Output, const FDynamicWindTransformProvider& Provider)
{
	// Arrows exist only inside the force volumes, so there is nothing to draw without forces.
	const TArray<FDynamicWindForce>& Forces = Provider.GetForces();
	if (Forces.Num() == 0)
	{
		return;
	}

	const double CellSize = FMath::Max(1.0f, DynamicWindDebug::CVarArrowCellSize.GetValueOnRenderThread());

	// Enumerate the world-grid nodes (integer multiples of the cell size) that fall inside any force's
	// sphere, deduplicated so overlapping forces share a single arrow per node. This is camera-
	// independent: the arrows stay pinned to fixed world positions and only exist where wind does.
	TSet<FIntVector> Nodes;
	for (const FDynamicWindForce& Force : Forces)
	{
		if (Force.Radius <= 0.0f)
		{
			continue;
		}

		const FVector Origin(Force.Origin.X, Force.Origin.Y, Force.Origin.Z);
		const double Radius = Force.Radius;
		const double RadiusSq = Radius * Radius;

		const FIntVector MinNode(
			FMath::CeilToInt((Origin.X - Radius) / CellSize),
			FMath::CeilToInt((Origin.Y - Radius) / CellSize),
			FMath::CeilToInt((Origin.Z - Radius) / CellSize));
		const FIntVector MaxNode(
			FMath::FloorToInt((Origin.X + Radius) / CellSize),
			FMath::FloorToInt((Origin.Y + Radius) / CellSize),
			FMath::FloorToInt((Origin.Z + Radius) / CellSize));

		for (int32 Z = MinNode.Z; Z <= MaxNode.Z && Nodes.Num() < DynamicWindDebug::MaxArrows; ++Z)
		{
			for (int32 Y = MinNode.Y; Y <= MaxNode.Y && Nodes.Num() < DynamicWindDebug::MaxArrows; ++Y)
			{
				for (int32 X = MinNode.X; X <= MaxNode.X && Nodes.Num() < DynamicWindDebug::MaxArrows; ++X)
				{
					const FVector NodePos(X * CellSize, Y * CellSize, Z * CellSize);
					if (FVector::DistSquared(NodePos, Origin) <= RadiusSq)
					{
						Nodes.Add(FIntVector(X, Y, Z));
					}
				}
			}
		}
	}

	const uint32 NumArrows = static_cast<uint32>(Nodes.Num());
	if (NumArrows == 0)
	{
		return;
	}

	TArray<FVector4f> Positions;
	Positions.Reserve(Nodes.Num());
	for (const FIntVector& Node : Nodes)
	{
		Positions.Emplace(float(Node.X * CellSize), float(Node.Y * CellSize), float(Node.Z * CellSize), 0.0f);
	}

	const FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(View.GetShaderPlatform());
	FDynamicWindDebugArrowVS::FPermutationDomain PermutationVector;
	PermutationVector.Set<FDynamicWindDebugArrowVS::FVolumeSourceDim>(false);
	TShaderMapRef<FDynamicWindDebugArrowVS> VertexShader(ShaderMap, PermutationVector);
	TShaderMapRef<FDynamicWindDebugColorPS> PixelShader(ShaderMap);
	if (VertexShader.IsNull() || PixelShader.IsNull())
	{
		return;
	}

	FRDGBufferRef ForceBuffer = CreateStructuredBuffer(GraphBuilder, TEXT("DynamicWind.Debug.Forces"), Forces);
	FRDGBufferRef PositionBuffer = CreateStructuredBuffer(GraphBuilder, TEXT("DynamicWind.Debug.ArrowPositions"), Positions);

	FDynamicWindDebugArrowPassParameters* PassParameters = GraphBuilder.AllocParameters<FDynamicWindDebugArrowPassParameters>();
	PassParameters->VS.View = View.ViewUniformBuffer;
	PassParameters->VS.Forces = GraphBuilder.CreateSRV(ForceBuffer);
	PassParameters->VS.ArrowPositions = GraphBuilder.CreateSRV(PositionBuffer);
	PassParameters->VS.NumForces = static_cast<uint32>(Forces.Num());
	PassParameters->VS.NumArrows = NumArrows;
	PassParameters->VS.ArrowScale = DynamicWindDebug::CVarArrowScale.GetValueOnRenderThread();
	PassParameters->VS.ArrowMaxSpeed = DynamicWindDebug::CVarArrowMaxSpeed.GetValueOnRenderThread();
	PassParameters->VS.ArrowMinSpeed = DynamicWindDebug::CVarArrowMinSpeed.GetValueOnRenderThread();

	// Bound even though this permutation never samples it: RDG validates every resource in the struct.
	PassParameters->VS.ArrowVolumeTexture = GraphBuilder.CreateSRV(GSystemTextures.GetVolumetricBlackDummy(GraphBuilder));
	PassParameters->VS.ArrowVolumeResolution = FUintVector3(1, 1, 1);
	PassParameters->VS.ArrowVolumeSampleCounts = FUintVector3(1, 1, 1);
	PassParameters->VS.ArrowVolumeStride = 1;
	PassParameters->PS.RenderTargets[0] = Output.GetRenderTargetBinding();

	AddDynamicWindDebugArrowPass(GraphBuilder, RDG_EVENT_NAME("DynamicWindDebugForceArrows"),
		VertexShader, PixelShader, PassParameters, Output.ViewRect, NumArrows);
}

namespace DynamicWindDebug
{
	/** Line list for AddDynamicWindDebugForceLinePass. W carries the turbo colormap coordinate. */
	struct FLineBuilder
	{
		TArray<FVector4f> Vertices;

		void AddLine(const FVector3f& A, const FVector3f& B, float Color)
		{
			Vertices.Add(FVector4f(A, Color));
			Vertices.Add(FVector4f(B, Color));
		}

		void AddCircle(const FVector3f& Center, const FVector3f& AxisA, const FVector3f& AxisB, float Radius, float Color)
		{
			constexpr int32 Segments = 32;
			FVector3f Previous = Center + AxisA * Radius;
			for (int32 Segment = 1; Segment <= Segments; ++Segment)
			{
				const float Angle = 2.0f * UE_PI * float(Segment) / float(Segments);
				const FVector3f Current = Center + (AxisA * FMath::Cos(Angle) + AxisB * FMath::Sin(Angle)) * Radius;
				AddLine(Previous, Current, Color);
				Previous = Current;
			}
		}

		void AddSphere(const FVector3f& Center, float Radius, float Color)
		{
			AddCircle(Center, FVector3f::UnitX(), FVector3f::UnitY(), Radius, Color);
			AddCircle(Center, FVector3f::UnitX(), FVector3f::UnitZ(), Radius, Color);
			AddCircle(Center, FVector3f::UnitY(), FVector3f::UnitZ(), Radius, Color);
		}

		/** Draws a volume in the cull's (StartRadius, End) encoding: End.w >= 0 is a cone, otherwise a capsule. */
		void AddCullVolume(const FVector4f& StartRadius, const FVector4f& End, float Color)
		{
			const FVector3f Start(StartRadius);
			const FVector3f EndPosition(End);
			const float Radius = StartRadius.W;
			const FVector3f Segment = EndPosition - Start;
			const float Length = Segment.Size();
			if (Length <= UE_KINDA_SMALL_NUMBER)
			{
				AddSphere(Start, Radius, Color);
				return;
			}

			const FVector3f Axis = Segment / Length;
			const FVector3f Reference = FMath::Abs(Axis.Z) < 0.99f ? FVector3f::UnitZ() : FVector3f::UnitY();
			const FVector3f SideA = FVector3f::CrossProduct(Axis, Reference).GetSafeNormal();
			const FVector3f SideB = FVector3f::CrossProduct(Axis, SideA).GetSafeNormal();

			if (End.W >= 0.0f)
			{
				// The cull clips the cone to a sphere of Radius around the apex, so the rim sits on that sphere.
				const float CosHalfAngle = FMath::Clamp(End.W, 0.0f, 1.0f);
				const float SinHalfAngle = FMath::Sqrt(1.0f - CosHalfAngle * CosHalfAngle);
				const FVector3f RimCenter = Start + Axis * (Radius * CosHalfAngle);
				const float RimRadius = Radius * SinHalfAngle;
				AddCircle(RimCenter, SideA, SideB, RimRadius, Color);
				for (int32 SideIndex = 0; SideIndex < 4; ++SideIndex)
				{
					const float Angle = 0.5f * UE_PI * float(SideIndex);
					const FVector3f RimOffset = (SideA * FMath::Cos(Angle) + SideB * FMath::Sin(Angle)) * RimRadius;
					AddLine(Start, RimCenter + RimOffset, Color);
				}
				return;
			}

			AddSphere(Start, Radius, Color);
			AddSphere(EndPosition, Radius, Color);
			AddCircle(Start, SideA, SideB, Radius, Color);
			AddCircle(EndPosition, SideA, SideB, Radius, Color);
			for (int32 SideIndex = 0; SideIndex < 4; ++SideIndex)
			{
				const float Angle = 0.5f * UE_PI * float(SideIndex);
				const FVector3f Offset = (SideA * FMath::Cos(Angle) + SideB * FMath::Sin(Angle)) * Radius;
				AddLine(Start + Offset, EndPosition + Offset, Color);
			}
		}
	};

	constexpr float PairingVolumeColor = 0.85f;
	constexpr float PromotionVolumeColor = 0.35f;
}

void FDynamicWindDebugViewExtension::RenderForceHistoryVolumes(
	FRDGBuilder& GraphBuilder,
	const FSceneView& View,
	const FScreenPassRenderTarget& Output,
	const FDynamicWindTransformProvider& Provider)
{
	DynamicWindDebug::FLineBuilder Lines;

	const TArray<FDynamicWindForce>& Forces = Provider.GetForces();
	const TArray<FDynamicWindForceHistorySample>& History = Provider.GetForceHistory();
	for (int32 ForceIndex = 0; ForceIndex < Forces.Num(); ++ForceIndex)
	{
		const FDynamicWindForce& Force = Forces[ForceIndex];
		const uint32 Offset = GetForceHistoryOffset(Force);
		const uint32 Count = GetForceHistoryCount(Force);
		if (Count == 0u || Offset + Count > uint32(History.Num()))
		{
			continue;
		}

		for (uint32 SampleIndex = 0; SampleIndex < Count; ++SampleIndex)
		{
			const FDynamicWindForceHistorySample& Sample = History[Offset + SampleIndex];
			if (FMath::IsNearlyZero(Sample.Strength))
			{
				continue;
			}
			const float Color = Count > 1u ? float(SampleIndex) / float(Count - 1u) : 1.0f;
			Lines.AddSphere(Sample.Origin, Sample.Radius, Color);
			if (SampleIndex > 0u && !FMath::IsNearlyZero(History[Offset + SampleIndex - 1u].Strength))
			{
				Lines.AddLine(History[Offset + SampleIndex - 1u].Origin, Sample.Origin, Color);
			}
		}
	}

	AddDynamicWindDebugForceLinePass(GraphBuilder, View, Output, Lines.Vertices);
}

void FDynamicWindDebugViewExtension::RenderCullVolumes(
	FRDGBuilder& GraphBuilder,
	const FSceneView& View,
	const FScreenPassRenderTarget& Output,
	const FDynamicWindTransformProvider& Provider,
	bool bDrawPairing,
	bool bDrawPromotion)
{
	DynamicWindDebug::FLineBuilder Lines;

	for (const FDynamicWindCullVolume& CullVolume : Provider.GetDebugState().CullVolumes)
	{
		if (bDrawPairing)
		{
			Lines.AddCullVolume(CullVolume.PairingStart, CullVolume.PairingEnd, DynamicWindDebug::PairingVolumeColor);
		}

		// A negative promotion radius marks a force that is currently inactive and cannot promote.
		if (bDrawPromotion && CullVolume.PromotionStart.W >= 0.0f)
		{
			Lines.AddCullVolume(CullVolume.PromotionStart, CullVolume.PromotionEnd, DynamicWindDebug::PromotionVolumeColor);
		}
	}

	AddDynamicWindDebugForceLinePass(GraphBuilder, View, Output, Lines.Vertices);
}

void FDynamicWindDebugViewExtension::RenderForceHistoryGraphs(
	FRDGBuilder& GraphBuilder,
	const FSceneView& View,
	const FScreenPassRenderTarget& Output,
	const FDynamicWindTransformProvider& Provider,
	int32 DetailMode)
{
	const TArray<FDynamicWindForce>& Forces = Provider.GetForces();
	const TArray<FDynamicWindForceHistorySample>& History = Provider.GetForceHistory();
	const TArray<uint64>& SourceIds = Provider.GetDebugState().ForceSourceIds;
	if (Forces.IsEmpty())
	{
		return;
	}

	struct FForceHistoryLabel
	{
		FVector2f Position;
		FString Text;
		FLinearColor Color;
	};
	struct FForceHistoryCard
	{
		FVector2f Position;
		FVector2f Size;
	};

	const float MarginX = 24.0f;
	const float MarginY = 52.0f;
	const float CardWidth = 460.0f;
	const float CardHeight = DetailMode >= 2 ? 172.0f : 156.0f;
	const float CardGap = 10.0f;
	const float GraphLeftOffset = 14.0f;
	const float GraphRightOffset = 14.0f;
	const float GraphTopOffset = 54.0f;
	const float StrengthLaneHeight = 38.0f;
	const float VelocityLaneHeight = DetailMode >= 2 ? 52.0f : 36.0f;
	const int32 RowsPerColumn = FMath::Max(1, FMath::FloorToInt(
		(float(Output.ViewRect.Height()) - MarginY) / (CardHeight + CardGap)));
	const float VelocityRange = FMath::Max(
		DynamicWindDebug::CVarForceHistoryVelocityRange.GetValueOnRenderThread(), 0.01f);
	const float StrengthRange = FMath::Max(
		DynamicWindDebug::CVarForceHistoryStrengthRange.GetValueOnRenderThread(), 0.01f);

	TArray<FVector4f> Vertices;
	TArray<FForceHistoryLabel> Labels;
	TArray<FForceHistoryCard> Cards;
	Vertices.Reserve(Forces.Num() * 256);
	Labels.Reserve(Forces.Num() * 5 + 1);
	Cards.Reserve(Forces.Num());

	auto AddLine = [&Vertices](float X0, float Y0, float X1, float Y1, float Color)
	{
		Vertices.Emplace(X0, Y0, 0.0f, Color);
		Vertices.Emplace(X1, Y1, 0.0f, Color);
	};
	auto AddRect = [&AddLine](float Left, float Top, float Right, float Bottom, float Color)
	{
		AddLine(Left, Top, Right, Top, Color);
		AddLine(Right, Top, Right, Bottom, Color);
		AddLine(Right, Bottom, Left, Bottom, Color);
		AddLine(Left, Bottom, Left, Top, Color);
	};
	auto SourceColor = [](uint64 SourceId)
	{
		const uint32 Hash = GetTypeHash(SourceId);
		return 0.12f + 0.76f * (float(Hash & 0xFFFFu) / 65535.0f);
	};
	auto AddPolyline = [&AddLine](
		TConstArrayView<FDynamicWindForceHistorySample> Samples,
		float Left,
		float Right,
		float CenterY,
		float HalfHeight,
		float Range,
		float Color,
		auto GetValue)
	{
		if (Samples.Num() < 2)
		{
			return;
		}

		const float OldestTime = Samples[0].SampleTime;
		const float NewestTime = Samples.Last().SampleTime;
		const float TimeSpan = FMath::Max(NewestTime - OldestTime, UE_KINDA_SMALL_NUMBER);
		for (int32 SampleIndex = 1; SampleIndex < Samples.Num(); ++SampleIndex)
		{
			const FDynamicWindForceHistorySample& Previous = Samples[SampleIndex - 1];
			const FDynamicWindForceHistorySample& Current = Samples[SampleIndex];
			const float X0 = FMath::Lerp(Left, Right, (Previous.SampleTime - OldestTime) / TimeSpan);
			const float X1 = FMath::Lerp(Left, Right, (Current.SampleTime - OldestTime) / TimeSpan);
			const float Y0 = CenterY - FMath::Clamp(GetValue(Previous) / Range, -1.0f, 1.0f) * HalfHeight;
			const float Y1 = CenterY - FMath::Clamp(GetValue(Current) / Range, -1.0f, 1.0f) * HalfHeight;
			AddLine(X0, Y0, X1, Y1, Color);
		}
	};

	Labels.Add({FVector2f(MarginX + 8.0f, 25.0f),
		FString::Printf(TEXT("DYNAMIC WIND - ACTIVE FORCE HISTORY   %d forces"), Forces.Num()),
		FLinearColor(0.85f, 0.90f, 1.0f)});

	for (int32 ForceIndex = 0; ForceIndex < Forces.Num(); ++ForceIndex)
	{
		const int32 Column = ForceIndex / RowsPerColumn;
		const int32 Row = ForceIndex % RowsPerColumn;
		const float Left = MarginX + float(Column) * (CardWidth + CardGap);
		const float Top = MarginY + float(Row) * (CardHeight + CardGap);
		const float Right = Left + CardWidth;
		const float Bottom = Top + CardHeight;
		const uint64 SourceId = SourceIds.IsValidIndex(ForceIndex) ? SourceIds[ForceIndex] : uint64(ForceIndex);
		const float ForceColor = SourceColor(SourceId);
		Cards.Add({FVector2f(Left, Top), FVector2f(CardWidth, CardHeight)});
		AddRect(Left, Top, Right, Bottom, ForceColor);

		const FDynamicWindForce& Force = Forces[ForceIndex];
		const uint32 Offset = GetForceHistoryOffset(Force);
		const uint32 Count = GetForceHistoryCount(Force);
		const bool bValidHistory = Count > 0u && Offset + Count <= uint32(History.Num());
		const TConstArrayView<FDynamicWindForceHistorySample> Samples = bValidHistory
			? MakeArrayView(History).Slice(Offset, Count)
			: TConstArrayView<FDynamicWindForceHistorySample>();
		const float CurrentStrength = Samples.IsEmpty() ? Force.Strength : Samples.Last().Strength;
		// History stores source velocity in cm/s; graph ranges and labels use m/s.
		const float CurrentSpeed = Samples.IsEmpty() ? 0.0f : Samples.Last().SourceVelocity.Size() * 0.01f;

		Labels.Add({FVector2f(Left + 8.0f, Top + 5.0f),
			FString::Printf(TEXT("[%d] Source 0x%016llX   N=%u"), ForceIndex, SourceId, Count),
			FLinearColor(0.85f, 0.90f, 1.0f)});
		Labels.Add({FVector2f(Left + 8.0f, Top + 19.0f),
			FString::Printf(TEXT("speed %.2f m/s   strength %+.1f Pa"), CurrentSpeed, CurrentStrength),
			FLinearColor(0.80f, 0.80f, 0.80f)});

		const float GraphLeft = Left + GraphLeftOffset;
		const float GraphRight = Right - GraphRightOffset;
		Labels.Add({FVector2f(GraphLeft, Top + 38.0f),
			DetailMode >= 2 ? TEXT("VELOCITY  |v| + x/y/z  (m/s)") : TEXT("VELOCITY  |v|  (m/s)"),
			FLinearColor(0.70f, 0.76f, 0.84f)});
		const float VelocityTop = Top + GraphTopOffset;
		const float VelocityBottom = VelocityTop + VelocityLaneHeight;
		const float VelocityCenter = DetailMode >= 2
			? 0.5f * (VelocityTop + VelocityBottom)
			: VelocityBottom;
		const float VelocityHalfHeight = DetailMode >= 2
			? 0.5f * VelocityLaneHeight - 2.0f
			: VelocityLaneHeight - 2.0f;
		AddRect(GraphLeft, VelocityTop, GraphRight, VelocityBottom, 0.05f);
		AddLine(GraphLeft, VelocityCenter, GraphRight, VelocityCenter, 0.12f);

		if (!Samples.IsEmpty())
		{
			AddPolyline(Samples, GraphLeft, GraphRight, VelocityCenter, VelocityHalfHeight,
				VelocityRange, ForceColor,
				[](const FDynamicWindForceHistorySample& Sample) { return Sample.SourceVelocity.Size() * 0.01f; });
			if (DetailMode >= 2)
			{
				AddPolyline(Samples, GraphLeft, GraphRight, VelocityCenter, VelocityHalfHeight,
					VelocityRange, 0.92f,
					[](const FDynamicWindForceHistorySample& Sample) { return Sample.SourceVelocity.X * 0.01f; });
				AddPolyline(Samples, GraphLeft, GraphRight, VelocityCenter, VelocityHalfHeight,
					VelocityRange, 0.50f,
					[](const FDynamicWindForceHistorySample& Sample) { return Sample.SourceVelocity.Y * 0.01f; });
				AddPolyline(Samples, GraphLeft, GraphRight, VelocityCenter, VelocityHalfHeight,
					VelocityRange, 0.20f,
					[](const FDynamicWindForceHistorySample& Sample) { return Sample.SourceVelocity.Z * 0.01f; });
			}
		}

		const float StrengthLabelY = VelocityBottom + 5.0f;
		Labels.Add({FVector2f(GraphLeft, StrengthLabelY), TEXT("STRENGTH  (Pa)"),
			FLinearColor(0.70f, 0.76f, 0.84f)});
		const float StrengthTop = StrengthLabelY + 15.0f;
		const float StrengthBottom = StrengthTop + StrengthLaneHeight;
		const float StrengthCenter = 0.5f * (StrengthTop + StrengthBottom);
		AddRect(GraphLeft, StrengthTop, GraphRight, StrengthBottom, 0.05f);
		AddLine(GraphLeft, StrengthCenter, GraphRight, StrengthCenter, 0.12f);
		if (!Samples.IsEmpty())
		{
			AddPolyline(Samples, GraphLeft, GraphRight, StrengthCenter, 0.5f * StrengthLaneHeight - 2.0f,
				StrengthRange, ForceColor,
				[](const FDynamicWindForceHistorySample& Sample) { return Sample.Strength; });
		}
	}

	AddDrawCanvasPass(GraphBuilder, RDG_EVENT_NAME("DynamicWindForceHistoryBackgrounds"), View,
		FScreenPassRenderTarget(Output.Texture, ERenderTargetLoadAction::ELoad),
		[Cards, MarginX](FCanvas& Canvas)
		{
			Canvas.SetBaseTransform(Canvas.CalcBaseTransform2D(
				Canvas.GetViewRect().Width(), Canvas.GetViewRect().Height()));
			FCanvasTileItem Header(
				FVector2D(MarginX, 18.0f), FVector2D(460.0f, 28.0f),
				FLinearColor(0.015f, 0.02f, 0.03f, 0.92f));
			Header.BlendMode = SE_BLEND_Translucent;
			Canvas.DrawItem(Header);
			for (const FForceHistoryCard& Card : Cards)
			{
				FCanvasTileItem Tile(
					FVector2D(Card.Position), FVector2D(Card.Size),
					FLinearColor(0.015f, 0.02f, 0.03f, 0.88f));
				Tile.BlendMode = SE_BLEND_Translucent;
				Canvas.DrawItem(Tile);
			}
		});

	AddDynamicWindDebugForceLinePass(GraphBuilder, View, Output, Vertices, true);
	AddDrawCanvasPass(GraphBuilder, RDG_EVENT_NAME("DynamicWindForceHistoryLabels"), View,
		FScreenPassRenderTarget(Output.Texture, ERenderTargetLoadAction::ELoad),
		[Labels = MoveTemp(Labels)](FCanvas& Canvas)
		{
			Canvas.SetBaseTransform(Canvas.CalcBaseTransform2D(
				Canvas.GetViewRect().Width(), Canvas.GetViewRect().Height()));
			const UFont* Font = GEngine != nullptr ? GEngine->GetSmallFont() : nullptr;
			if (Font == nullptr)
			{
				return;
			}
			for (const FForceHistoryLabel& Label : Labels)
			{
				Canvas.DrawShadowedString(Label.Position.X, Label.Position.Y, *Label.Text, Font, Label.Color);
			}
		});
}

void FDynamicWindDebugViewExtension::RenderVolumeArrows(FRDGBuilder& GraphBuilder, const FSceneView& View, const FScreenPassRenderTarget& Output, const FDynamicWindTransformProvider& Provider)
{
	const TArray<FDynamicWindExternalVolume>& Volumes = Provider.GetExternalVolumes();
	if (Volumes.Num() == 0)
	{
		return;
	}

	const FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(View.GetShaderPlatform());
	FDynamicWindDebugArrowVS::FPermutationDomain PermutationVector;
	PermutationVector.Set<FDynamicWindDebugArrowVS::FVolumeSourceDim>(true);
	TShaderMapRef<FDynamicWindDebugArrowVS> VertexShader(ShaderMap, PermutationVector);
	TShaderMapRef<FDynamicWindDebugColorPS> PixelShader(ShaderMap);
	if (VertexShader.IsNull() || PixelShader.IsNull())
	{
		return;
	}

	const uint32 Stride = uint32(FMath::Max(DynamicWindDebug::CVarVolumeArrowStride.GetValueOnRenderThread(), 1));
	const float ArrowScale = DynamicWindDebug::CVarVolumeArrowScale.GetValueOnRenderThread();
	const float MaxSpeed = DynamicWindDebug::CVarArrowMaxSpeed.GetValueOnRenderThread();
	const float MinSpeed = DynamicWindDebug::CVarArrowMinSpeed.GetValueOnRenderThread();

	// The simulation passes register these textures earlier in the same graph; a second FRDGTexture over one
	// RHI texture would break transition tracking.
	auto RegisterVolumeTexture = [&GraphBuilder](FRHITexture* VolumeRHI) -> FRDGTextureRef
	{
		FRDGTextureRef Found = GraphBuilder.FindExternalTexture(VolumeRHI);
		return Found != nullptr
			? Found
			: GraphBuilder.RegisterExternalTexture(CreateRenderTarget(VolumeRHI, TEXT("DynamicWind.Debug.ExternalVolume")));
	};

	// Stand-ins for the bindings this permutation shares with the force-arrow path but never reads.
	FRDGBufferRef EmptyForceBuffer = CreateStructuredBuffer(GraphBuilder, TEXT("DynamicWind.Debug.VolumeArrowForces"),
		TArray<FDynamicWindForce>({ FDynamicWindForce() }));
	FRDGBufferRef EmptyPositionBuffer = CreateStructuredBuffer(GraphBuilder, TEXT("DynamicWind.Debug.VolumeArrowPositions"),
		TArray<FVector4f>({ FVector4f::Zero() }));

	const FIntRect ViewRect = Output.ViewRect;

	// Own cap, the same size as the force-arrow path's: at stride 1 a single mid-size volume already runs to
	// millions of texels. With both arrow modes on the two caps apply independently.
	uint32 ArrowBudget = uint32(DynamicWindDebug::MaxArrows);

	for (int32 VolumeIndex = 0; VolumeIndex < Volumes.Num(); ++VolumeIndex)
	{
		if (ArrowBudget == 0u)
		{
			break;
		}

		const FDynamicWindExternalVolume& Volume = Volumes[VolumeIndex];
		if (!Volume.Texture.IsValid() || Volume.Resolution.GetMin() <= 0)
		{
			continue;
		}

		const FUintVector3 SampleCounts(
			FMath::DivideAndRoundUp(uint32(Volume.Resolution.X), Stride),
			FMath::DivideAndRoundUp(uint32(Volume.Resolution.Y), Stride),
			FMath::DivideAndRoundUp(uint32(Volume.Resolution.Z), Stride));
		const uint32 NumArrows = FMath::Min(SampleCounts.X * SampleCounts.Y * SampleCounts.Z, ArrowBudget);
		if (NumArrows == 0)
		{
			continue;
		}
		ArrowBudget -= NumArrows;

		FDynamicWindDebugArrowPassParameters* PassParameters = GraphBuilder.AllocParameters<FDynamicWindDebugArrowPassParameters>();
		PassParameters->VS.View = View.ViewUniformBuffer;
		PassParameters->VS.Forces = GraphBuilder.CreateSRV(EmptyForceBuffer);
		PassParameters->VS.ArrowPositions = GraphBuilder.CreateSRV(EmptyPositionBuffer);
		PassParameters->VS.NumForces = 0;
		PassParameters->VS.NumArrows = NumArrows;
		PassParameters->VS.ArrowScale = ArrowScale;
		PassParameters->VS.ArrowMaxSpeed = MaxSpeed;
		PassParameters->VS.ArrowMinSpeed = MinSpeed;
		PassParameters->VS.ArrowVolumeTexture = GraphBuilder.CreateSRV(RegisterVolumeTexture(Volume.Texture));
		PassParameters->VS.ArrowVolumeUVToWorld = Volume.VolumeUVToWorld;
		PassParameters->VS.ArrowVolumeResolution = FUintVector3(uint32(Volume.Resolution.X), uint32(Volume.Resolution.Y), uint32(Volume.Resolution.Z));
		PassParameters->VS.ArrowVolumeSampleCounts = SampleCounts;
		PassParameters->VS.ArrowVolumeStride = Stride;
		PassParameters->VS.ArrowVolumeVelocityToMeters = Volume.VelocityToMeters;
		PassParameters->PS.RenderTargets[0] = Output.GetRenderTargetBinding();

		AddDynamicWindDebugArrowPass(GraphBuilder,
			RDG_EVENT_NAME("DynamicWindDebugVolumeArrows [Volume: %d, Arrows: %u]", VolumeIndex, NumArrows),
			VertexShader, PixelShader, PassParameters, ViewRect, NumArrows);
	}
}

void FDynamicWindDebugViewExtension::RenderExternalOccupancyVolume(FRDGBuilder& GraphBuilder, const FSceneView& View, const FScreenPassRenderTarget& Output, const FDynamicWindTransformProvider& Provider)
{
	const TArray<FDynamicWindExternalVolume>& Volumes = Provider.GetExternalVolumes();
	FRDGBufferRef OccupancyRDG = FDynamicWindProviderDebugState::RegisterBuffer(GraphBuilder, Provider.GetDebugState().ExternalOccupancyBuffer);
	if (Volumes.Num() == 0 || OccupancyRDG == nullptr)
	{
		return;
	}

	const int32 VolumeIndex = FMath::Clamp(DynamicWindDebug::CVarOccupancyVolume.GetValueOnRenderThread(), 0, Volumes.Num() - 1);
	const FDynamicWindExternalVolume& Volume = Volumes[VolumeIndex];
	if (Volume.NumOccupancyLevels == 0 || Volume.Resolution.GetMin() <= 0)
	{
		return;
	}

	const uint32 Level = uint32(FMath::Clamp<int32>(
		DynamicWindDebug::CVarOccupancyLevel.GetValueOnRenderThread(), 0, int32(Volume.NumOccupancyLevels) - 1));
	const FUintVector4 LevelInfo = Volume.OccupancyLevelInfo[Level];
	const FUintVector3 LevelResolution(
		FMath::DivideAndRoundUp(uint32(Volume.Resolution.X), 1u << Level),
		FMath::DivideAndRoundUp(uint32(Volume.Resolution.Y), 1u << Level),
		FMath::DivideAndRoundUp(uint32(Volume.Resolution.Z), 1u << Level));
	const uint32 NumCells = LevelResolution.X * LevelResolution.Y * LevelResolution.Z;
	const uint32 MaxCells = uint32(FMath::Max(DynamicWindDebug::CVarOccupancyMaxCells.GetValueOnRenderThread(), 1));
	const uint32 DrawCells = FMath::Min(NumCells, MaxCells);
	const uint32 RequiredUints = LevelInfo.W + LevelInfo.X * LevelInfo.Y * LevelInfo.Z;
	if (OccupancyRDG->Desc.NumElements < RequiredUints || DrawCells == 0)
	{
		return;
	}

	if (DrawCells < NumCells)
	{
		static uint32 GLastReportedCellCount = 0;
		if (GLastReportedCellCount != NumCells)
		{
			GLastReportedCellCount = NumCells;
			UE_LOG(LogDynamicWind, Warning,
				TEXT("DynamicWind.Debug.Occupancy is drawing %u of %u cells at level %u; everything above ")
				TEXT("that z height is cut off. Raise DynamicWind.Debug.Occupancy.MaxCells, or the Level."),
				DrawCells, NumCells, Level);
		}
	}

	const FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(View.GetShaderPlatform());
	TShaderMapRef<FDynamicWindDebugOccupancyVolumeVS> VertexShader(ShaderMap);
	TShaderMapRef<FDynamicWindDebugColorPS> PixelShader(ShaderMap);
	if (VertexShader.IsNull() || PixelShader.IsNull())
	{
		return;
	}

	FDynamicWindDebugOccupancyVolumePassParameters* PassParameters = GraphBuilder.AllocParameters<FDynamicWindDebugOccupancyVolumePassParameters>();
	PassParameters->VS.View = View.ViewUniformBuffer;
	PassParameters->VS.OccupancyVolumeUVToWorld = Volume.VolumeUVToWorld;
	PassParameters->VS.OccupancyVolumeResolution = FUintVector3(uint32(Volume.Resolution.X), uint32(Volume.Resolution.Y), uint32(Volume.Resolution.Z));
	PassParameters->VS.OccupancyLevelResolution = LevelResolution;
	PassParameters->VS.OccupancyBlockDimensions = FUintVector3(LevelInfo.X, LevelInfo.Y, LevelInfo.Z);
	PassParameters->VS.OccupancyLevelOffset = LevelInfo.W;
	PassParameters->VS.OccupancyLevel = Level;
	PassParameters->VS.OccupancyLevelFraction = Volume.NumOccupancyLevels > 1
		? float(Level) / float(Volume.NumOccupancyLevels - 1)
		: 0.0f;
	PassParameters->VS.OccupancyNumCells = DrawCells;
	PassParameters->VS.OccupancyCellScale = FMath::Max(DynamicWindDebug::CVarOccupancyCellScale.GetValueOnRenderThread(), 0.01f);
	PassParameters->VS.OccupancyBits = GraphBuilder.CreateSRV(OccupancyRDG);
	PassParameters->PS.RenderTargets[0] = Output.GetRenderTargetBinding();

	const FIntRect ViewRect = Output.ViewRect;
	GraphBuilder.AddPass(
		RDG_EVENT_NAME("DynamicWindDebugOccupancyVolume [Volume: %d, Level: %u, Cells: %u]", VolumeIndex, Level, DrawCells),
		PassParameters,
		ERDGPassFlags::Raster,
		[VertexShader, PixelShader, PassParameters, ViewRect, DrawCells](FRDGAsyncTask, FRHICommandList& RHICmdList)
		{
			FGraphicsPipelineStateInitializer GraphicsPSOInit;
			RHICmdList.ApplyCachedRenderTargets(GraphicsPSOInit);
			RHICmdList.SetViewport(ViewRect.Min.X, ViewRect.Min.Y, 0.0f, ViewRect.Max.X, ViewRect.Max.Y, 1.0f);
			GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
			GraphicsPSOInit.BlendState = TStaticBlendState<>::GetRHI();
			GraphicsPSOInit.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
			GraphicsPSOInit.PrimitiveType = PT_LineList;
			GraphicsPSOInit.BoundShaderState.VertexDeclarationRHI = GEmptyVertexDeclaration.VertexDeclarationRHI;
			GraphicsPSOInit.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
			GraphicsPSOInit.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();
			SetGraphicsPipelineState(RHICmdList, GraphicsPSOInit, 0);
			SetShaderParameters(RHICmdList, VertexShader, VertexShader.GetVertexShader(), PassParameters->VS);
			SetShaderParameters(RHICmdList, PixelShader, PixelShader.GetPixelShader(), PassParameters->PS);
			RHICmdList.DrawPrimitive(0, DrawCells * 12u, 1);
		});
}

void FDynamicWindDebugViewExtension::RenderInstanceRings(FRDGBuilder& GraphBuilder, const FSceneView& View, const FScreenPassRenderTarget& Output, const FDynamicWindTransformProvider& Provider)
{
	const uint32 NumTrackSlots = Provider.GetNumTrackSlots();
	if (NumTrackSlots == 0)
	{
		return;
	}

	TRefCountPtr<FRDGPooledBuffer> TrackSlotsPooled = Provider.GetTrackSlotsPooledBuffer();
	if (!TrackSlotsPooled.IsValid())
	{
		return;
	}

	FScene* Scene = View.Family->Scene->GetRenderScene();
	if (Scene == nullptr)
	{
		return;
	}

	const uint32 RingSegments = static_cast<uint32>(FMath::Clamp(DynamicWindDebug::CVarRingSegments.GetValueOnRenderThread(), 3, 256));

	const FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(View.GetShaderPlatform());
	TShaderMapRef<FDynamicWindDebugRingVS> VertexShader(ShaderMap);
	TShaderMapRef<FDynamicWindDebugColorPS> PixelShader(ShaderMap);
	if (VertexShader.IsNull() || PixelShader.IsNull())
	{
		return;
	}

	// The track-slot pool is an external (persistent) buffer. If the provider already registered it
	// into this graph this frame, reuse that in-graph reference so the read is ordered after the
	// simulation writes; otherwise register it fresh (reads the previous frame's state, fine for debug).
	FRDGBufferRef TrackSlotsRDG = GraphBuilder.FindExternalBuffer(TrackSlotsPooled.GetReference());
	if (TrackSlotsRDG == nullptr)
	{
		TrackSlotsRDG = GraphBuilder.RegisterExternalBuffer(TrackSlotsPooled);
	}

	FDynamicWindDebugRingPassParameters* PassParameters = GraphBuilder.AllocParameters<FDynamicWindDebugRingPassParameters>();
	PassParameters->VS.View = View.ViewUniformBuffer;
	PassParameters->VS.GPUScene = Scene->GPUScene.GetShaderParameters(GraphBuilder);
	PassParameters->VS.TrackSlots = GraphBuilder.CreateSRV(TrackSlotsRDG);
	PassParameters->VS.NumTrackSlots = NumTrackSlots;
	PassParameters->VS.RingSegments = RingSegments;
	PassParameters->VS.RingRadius = DynamicWindDebug::CVarRingRadius.GetValueOnRenderThread();
	PassParameters->VS.ActiveSeconds = DynamicWindDebug::CVarRingActiveSeconds.GetValueOnRenderThread();
	PassParameters->VS.InstanceColor = FVector3f(0.10f, 0.90f, 0.20f);       // steady instance — green
	PassParameters->VS.DecayColor = FVector3f(0.90f, 0.15f, 0.10f);          // decaying — red
	PassParameters->VS.TransitioningColor = FVector3f(0.95f, 0.85f, 0.10f);  // coasting after force-driven activity - yellow
	PassParameters->PS.RenderTargets[0] = Output.GetRenderTargetBinding();

	const FIntRect ViewRect = Output.ViewRect;
	const uint32 LineCount = NumTrackSlots * RingSegments;

	GraphBuilder.AddPass(
		RDG_EVENT_NAME("DynamicWindDebugInstanceRings"),
		PassParameters,
		ERDGPassFlags::Raster,
		[VertexShader, PixelShader, PassParameters, ViewRect, LineCount](FRDGAsyncTask, FRHICommandList& RHICmdList)
		{
			FGraphicsPipelineStateInitializer GraphicsPSOInit;
			RHICmdList.ApplyCachedRenderTargets(GraphicsPSOInit);
			RHICmdList.SetViewport(ViewRect.Min.X, ViewRect.Min.Y, 0.0f, ViewRect.Max.X, ViewRect.Max.Y, 1.0f);

			GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
			GraphicsPSOInit.BlendState = TStaticBlendState<>::GetRHI();
			GraphicsPSOInit.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
			GraphicsPSOInit.PrimitiveType = PT_LineList;
			GraphicsPSOInit.BoundShaderState.VertexDeclarationRHI = GEmptyVertexDeclaration.VertexDeclarationRHI;
			GraphicsPSOInit.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
			GraphicsPSOInit.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();

			SetGraphicsPipelineState(RHICmdList, GraphicsPSOInit, 0);

			SetShaderParameters(RHICmdList, VertexShader, VertexShader.GetVertexShader(), PassParameters->VS);
			SetShaderParameters(RHICmdList, PixelShader, PixelShader.GetPixelShader(), PassParameters->PS);

			RHICmdList.DrawPrimitive(0, LineCount, 1);
		});
}


void FDynamicWindDebugViewExtension::RenderInstanceStates(FRDGBuilder& GraphBuilder, const FSceneView& View, const FScreenPassRenderTarget& Output, const FDynamicWindTransformProvider& Provider)
{
	FRDGBufferRef InstanceStatesRDG = FDynamicWindProviderDebugState::RegisterBuffer(GraphBuilder, Provider.GetDebugState().InstanceStatesBuffer);
	const uint32 NumInstanceStates = Provider.GetDebugState().InstanceStatesCapacity;
	if (InstanceStatesRDG == nullptr || NumInstanceStates == 0)
	{
		return;
	}

	FScene* Scene = View.Family->Scene->GetRenderScene();
	if (Scene == nullptr)
	{
		return;
	}

	const FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(View.GetShaderPlatform());
	TShaderMapRef<FDynamicWindDebugInstanceStateVS> VertexShader(ShaderMap);
	TShaderMapRef<FDynamicWindDebugColorPS> PixelShader(ShaderMap);
	if (VertexShader.IsNull() || PixelShader.IsNull())
	{
		return;
	}

	FDynamicWindDebugInstanceStatePassParameters* PassParameters = GraphBuilder.AllocParameters<FDynamicWindDebugInstanceStatePassParameters>();
	PassParameters->VS.View = View.ViewUniformBuffer;
	PassParameters->VS.GPUScene = Scene->GPUScene.GetShaderParameters(GraphBuilder);
	PassParameters->VS.InstanceStates = GraphBuilder.CreateSRV(InstanceStatesRDG);
	PassParameters->VS.NumInstanceStates = NumInstanceStates;
	PassParameters->VS.InstanceStateSize = FMath::Max(DynamicWindDebug::CVarInstanceStateSize.GetValueOnRenderThread(), 1.0f);
	PassParameters->PS.RenderTargets[0] = Output.GetRenderTargetBinding();

	const FIntRect ViewRect = Output.ViewRect;

	// Three axis-aligned segments per entry; empty entries collapse to a degenerate line in the vertex shader.
	const uint32 LineCount = NumInstanceStates * 3u;

	GraphBuilder.AddPass(
		RDG_EVENT_NAME("DynamicWindDebugInstanceStates"),
		PassParameters,
		ERDGPassFlags::Raster,
		[VertexShader, PixelShader, PassParameters, ViewRect, LineCount](FRDGAsyncTask, FRHICommandList& RHICmdList)
		{
			FGraphicsPipelineStateInitializer GraphicsPSOInit;
			RHICmdList.ApplyCachedRenderTargets(GraphicsPSOInit);
			RHICmdList.SetViewport(ViewRect.Min.X, ViewRect.Min.Y, 0.0f, ViewRect.Max.X, ViewRect.Max.Y, 1.0f);

			GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
			GraphicsPSOInit.BlendState = TStaticBlendState<>::GetRHI();
			GraphicsPSOInit.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
			GraphicsPSOInit.PrimitiveType = PT_LineList;
			GraphicsPSOInit.BoundShaderState.VertexDeclarationRHI = GEmptyVertexDeclaration.VertexDeclarationRHI;
			GraphicsPSOInit.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
			GraphicsPSOInit.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();

			SetGraphicsPipelineState(RHICmdList, GraphicsPSOInit, 0);

			SetShaderParameters(RHICmdList, VertexShader, VertexShader.GetVertexShader(), PassParameters->VS);
			SetShaderParameters(RHICmdList, PixelShader, PixelShader.GetPixelShader(), PassParameters->PS);

			RHICmdList.DrawPrimitive(0, LineCount, 1);
		});
}

void FDynamicWindDebugViewExtension::RenderFocusBoneGizmos(FRDGBuilder& GraphBuilder, const FSceneView& View, const FScreenPassRenderTarget& Output, FDynamicWindTransformProvider& Provider)
{
	TArray<FDynamicWindTransformProvider::FDebugAssetDesc> Assets;
	Provider.GetDebugAssets(Assets);
	if (Assets.Num() == 0)
	{
		return;
	}

	const uint32 NumTrackSlots = Provider.GetNumTrackSlots();
	if (NumTrackSlots == 0)
	{
		return;
	}

	// Build a per-AssetId table (NumBones, BoneDataOffset) so any collected slot can resolve its own bone
	// layout, and find the max bone count across assets — the per-instance stride used by the draw.
	uint32 MaxAssetInfoIndex = 0;
	uint32 MaxNumBones = 0;
	for (const FDynamicWindTransformProvider::FDebugAssetDesc& A : Assets)
	{
		MaxAssetInfoIndex = FMath::Max(MaxAssetInfoIndex, A.AssetInfoIndex);
		MaxNumBones = FMath::Max(MaxNumBones, A.NumBones);
	}
	if (MaxNumBones == 0)
	{
		return;
	}

	const uint32 NumAssetInfoEntries = MaxAssetInfoIndex + 1;
	TArray<FUintVector2> AssetBoneInfoData;
	AssetBoneInfoData.SetNumZeroed(NumAssetInfoEntries);
	for (const FDynamicWindTransformProvider::FDebugAssetDesc& A : Assets)
	{
		AssetBoneInfoData[A.AssetInfoIndex] = FUintVector2(A.NumBones, A.BoneDataOffset);
	}

	TRefCountPtr<FRDGPooledBuffer> TrackSlotsPooled = Provider.GetTrackSlotsPooledBuffer();
	TRefCountPtr<FRDGPooledBuffer> BendStatePooled = Provider.GetBendStatePooledBuffer();
	TRefCountPtr<FRDGPooledBuffer> WorldStatePooled = Provider.GetWorldStatePooledBuffer();
	if (!TrackSlotsPooled.IsValid() || !BendStatePooled.IsValid() || !WorldStatePooled.IsValid())
	{
		return;
	}

	FScene* Scene = View.Family->Scene->GetRenderScene();
	if (Scene == nullptr)
	{
		return;
	}

	auto RegisterExternal = [&GraphBuilder](const TRefCountPtr<FRDGPooledBuffer>& Pooled) -> FRDGBufferRef
	{
		FRDGBufferRef Ref = GraphBuilder.FindExternalBuffer(Pooled.GetReference());
		return Ref != nullptr ? Ref : GraphBuilder.RegisterExternalBuffer(Pooled);
	};

	FRDGBufferRef TrackSlotsRDG = RegisterExternal(TrackSlotsPooled);
	FRDGBufferRef BendStateRDG = RegisterExternal(BendStatePooled);
	FRDGBufferRef WorldStateRDG = RegisterExternal(WorldStatePooled);
	FRDGBufferRef BoneDataRDG = Provider.RegisterBoneDataBuffer(GraphBuilder);
	FRDGBufferRef DebugBoneDataRDG = Provider.RegisterDebugBoneDataBuffer(GraphBuilder);
	if (BoneDataRDG == nullptr || DebugBoneDataRDG == nullptr)
	{
		return;
	}

	FRDGBufferRef AssetBoneInfoRDG = CreateStructuredBuffer(GraphBuilder, TEXT("DynamicWind.Debug.AssetBoneInfo"), AssetBoneInfoData);

	const FGPUSceneResourceParameters GPUSceneParams = Scene->GPUScene.GetShaderParameters(GraphBuilder);
	const FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(View.GetShaderPlatform());

	const uint32 FocusInstanceCount = static_cast<uint32>(FMath::Clamp(
		DynamicWindDebug::CVarBoneInstanceCount.GetValueOnRenderThread(), 1, DynamicWindDebug::MaxBoneInstances));

	// Stable selection of the first N active slots across the slot pool (0xFFFFFFFF = empty slot); see FocusCollectCS.
	FRDGBufferRef SlotListBuffer = GraphBuilder.CreateBuffer(
		FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), FocusInstanceCount), TEXT("DynamicWind.Debug.FocusSlotList"));
	FRDGBufferUAVRef SlotListUAV = GraphBuilder.CreateUAV(SlotListBuffer);
	AddClearUAVPass(GraphBuilder, SlotListUAV, 0xFFFFFFFFu);

	{
		TShaderMapRef<FDynamicWindFocusCollectCS> ComputeShader(ShaderMap);
		if (ComputeShader.IsNull())
		{
			return;
		}

		FDynamicWindFocusCollectCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FDynamicWindFocusCollectCS::FParameters>();
		PassParameters->TrackSlots = GraphBuilder.CreateSRV(TrackSlotsRDG);
		PassParameters->RWFocusSlotList = SlotListUAV;
		PassParameters->NumTrackSlots = NumTrackSlots;
		PassParameters->FocusInstanceCount = FocusInstanceCount;

		FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("DynamicWindDebugFocusCollect"),
			ComputeShader, PassParameters, FIntVector(1, 1, 1));
	}

	TShaderMapRef<FDynamicWindFocusBoneVS> VertexShader(ShaderMap);
	TShaderMapRef<FDynamicWindDebugColorPS> PixelShader(ShaderMap);
	if (VertexShader.IsNull() || PixelShader.IsNull())
	{
		return;
	}

	const bool bDrawOscillators = DynamicWindDebug::CVarBoneEnable.GetValueOnRenderThread();
	const bool bBodyEnabled     = DynamicWindDebug::CVarBodyEnable.GetValueOnRenderThread();
	const bool bDrawJointRings  = bBodyEnabled && DynamicWindDebug::CVarSectionRingEnable.GetValueOnRenderThread();
	const bool bDrawAreaRings   = bBodyEnabled && DynamicWindDebug::CVarAreaRingEnable.GetValueOnRenderThread();
	const bool bDrawMassRings   = bBodyEnabled && DynamicWindDebug::CVarMassRingEnable.GetValueOnRenderThread();
	const bool bDrawFreqHeat    = bBodyEnabled && DynamicWindDebug::CVarFreqHeatEnable.GetValueOnRenderThread();
	const bool bDrawSettleHeat  = bBodyEnabled && DynamicWindDebug::CVarSettleHeatEnable.GetValueOnRenderThread();

	const float SwayScale = DynamicWindDebug::CVarBoneSwayScale.GetValueOnRenderThread();
	const float FlutterScale = DynamicWindDebug::CVarBoneFlutterScale.GetValueOnRenderThread();
	const float Threshold = DynamicWindDebug::CVarBoneThreshold.GetValueOnRenderThread();
	const uint32 RingSegments = static_cast<uint32>(FMath::Clamp(DynamicWindDebug::CVarRingSegments.GetValueOnRenderThread(), 3, 256));
	const FIntRect ViewRect = Output.ViewRect;

	// Shared vertex-stage bindings for every bone draw pass.
	auto FillVSParameters = [&](FDynamicWindFocusBoneVSParameters& VS)
	{
		VS.View = View.ViewUniformBuffer;
		VS.GPUScene = GPUSceneParams;
		VS.TrackSlots = GraphBuilder.CreateSRV(TrackSlotsRDG);
		VS.BendStateBuffer = GraphBuilder.CreateSRV(BendStateRDG);
		VS.WorldStateBuffer = GraphBuilder.CreateSRV(WorldStateRDG);
		VS.BoneDataBuffer = GraphBuilder.CreateSRV(BoneDataRDG);
		VS.DebugBoneDataBuffer = GraphBuilder.CreateSRV(DebugBoneDataRDG);
		VS.FocusSlotList = GraphBuilder.CreateSRV(SlotListBuffer);
		VS.AssetBoneInfo = GraphBuilder.CreateSRV(AssetBoneInfoRDG);
		VS.NumTrackSlots = NumTrackSlots;
		VS.NumAssetInfoEntries = NumAssetInfoEntries;
		VS.FocusInstanceCount = FocusInstanceCount;
		VS.FocusMaxNumBones = MaxNumBones;
		VS.RingSegments = RingSegments;
		VS.SwayScale = SwayScale;
		VS.FlutterScale = FlutterScale;
		VS.OscillatorThreshold = Threshold;
		VS.ClampThreshold = DynamicWindDebug::CVarBoneClampThreshold.GetValueOnRenderThread();
		VS.SectionRingScale = DynamicWindDebug::CVarSectionRingScale.GetValueOnRenderThread();
		VS.BodyMinRadius = DynamicWindDebug::CVarBodyMinRadius.GetValueOnRenderThread();
		VS.SwayColor = FVector3f(0.20f, 0.70f, 1.00f);    // sway — cyan
		VS.FlutterColor = FVector3f(1.00f, 0.55f, 0.10f); // flutter — orange
		VS.ClampColor = FVector3f(1.00f, 0.05f, 0.05f);   // clamped — red
		VS.SectionRingColor = FVector3f(1.80f, 1.60f, 0.10f); // structural cross-section — hot yellow
		VS.AreaRingScale = DynamicWindDebug::CVarAreaRingScale.GetValueOnRenderThread();
		VS.MassRingScale = DynamicWindDebug::CVarMassRingScale.GetValueOnRenderThread();
		// Matched to the editor-side mass viewer so the two read the same way.
		VS.AreaRingColor = FVector3f(0.10f, 1.70f, 0.45f);  // drag area — spring green
		VS.MassColor = FVector3f(1.60f, 0.45f, 0.00f);      // centre of mass — amber
		VS.FreqHeatMinHz = DynamicWindDebug::CVarFreqHeatMin.GetValueOnRenderThread();
		VS.FreqHeatMaxHz = DynamicWindDebug::CVarFreqHeatMax.GetValueOnRenderThread();
		VS.FreqHeatScale = DynamicWindDebug::CVarFreqHeatScale.GetValueOnRenderThread();
		VS.FreqHeatMinRadius = DynamicWindDebug::CVarFreqHeatMinRadius.GetValueOnRenderThread();
		VS.SettleHeatMinSec = DynamicWindDebug::CVarSettleHeatMin.GetValueOnRenderThread();
		VS.SettleHeatMaxSec = DynamicWindDebug::CVarSettleHeatMax.GetValueOnRenderThread();
		VS.SettleHeatScale = DynamicWindDebug::CVarSettleHeatScale.GetValueOnRenderThread();
		VS.SettleHeatMinRadius = DynamicWindDebug::CVarSettleHeatMinRadius.GetValueOnRenderThread();
	};

	auto AddBoneLinePass = [&](const TCHAR* PassName, uint32 FocusMode, FDynamicWindFocusBonePassParameters* PassParameters, uint32 LineCount)
	{
		PassParameters->VS.FocusMode = FocusMode;
		GraphBuilder.AddPass(
			RDG_EVENT_NAME("%s", PassName),
			PassParameters,
			ERDGPassFlags::Raster,
			[VertexShader, PixelShader, PassParameters, ViewRect, LineCount](FRDGAsyncTask, FRHICommandList& RHICmdList)
			{
				FGraphicsPipelineStateInitializer GraphicsPSOInit;
				RHICmdList.ApplyCachedRenderTargets(GraphicsPSOInit);
				RHICmdList.SetViewport(ViewRect.Min.X, ViewRect.Min.Y, 0.0f, ViewRect.Max.X, ViewRect.Max.Y, 1.0f);

				GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
				GraphicsPSOInit.BlendState = TStaticBlendState<>::GetRHI();
				GraphicsPSOInit.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
				GraphicsPSOInit.PrimitiveType = PT_LineList;
				GraphicsPSOInit.BoundShaderState.VertexDeclarationRHI = GEmptyVertexDeclaration.VertexDeclarationRHI;
				GraphicsPSOInit.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
				GraphicsPSOInit.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();

				SetGraphicsPipelineState(RHICmdList, GraphicsPSOInit, 0);

				SetShaderParameters(RHICmdList, VertexShader, VertexShader.GetVertexShader(), PassParameters->VS);
				SetShaderParameters(RHICmdList, PixelShader, PixelShader.GetPixelShader(), PassParameters->PS);

				RHICmdList.DrawPrimitive(0, LineCount, 1);
			});
	};

	// Sway vectors: one arrow (three line segments) per bone, for each of the N collected instances.
	if (bDrawOscillators)
	{
		FDynamicWindFocusBonePassParameters* PassParameters = GraphBuilder.AllocParameters<FDynamicWindFocusBonePassParameters>();
		FillVSParameters(PassParameters->VS);
		PassParameters->PS.RenderTargets[0] = Output.GetRenderTargetBinding();
		AddBoneLinePass(TEXT("DynamicWindDebugBoneSway"), DYNAMIC_WIND_FOCUS_MODE_SWAY, PassParameters, FocusInstanceCount * MaxNumBones * 3u);
	}

	// Flutter amplitude discs at the sway tips: one ring per bone, for each of the N collected instances.
	if (bDrawOscillators)
	{
		FDynamicWindFocusBonePassParameters* PassParameters = GraphBuilder.AllocParameters<FDynamicWindFocusBonePassParameters>();
		FillVSParameters(PassParameters->VS);
		PassParameters->PS.RenderTargets[0] = Output.GetRenderTargetBinding();
		AddBoneLinePass(TEXT("DynamicWindDebugBoneFlutter"), DYNAMIC_WIND_FOCUS_MODE_FLUTTER, PassParameters, FocusInstanceCount * MaxNumBones * RingSegments);
	}

	// Structural cross-section rings at the joints: one ring per bone, sized by the analyzer's radius.
	if (bDrawJointRings)
	{
		FDynamicWindFocusBonePassParameters* PassParameters = GraphBuilder.AllocParameters<FDynamicWindFocusBonePassParameters>();
		FillVSParameters(PassParameters->VS);
		PassParameters->PS.RenderTargets[0] = Output.GetRenderTargetBinding();
		AddBoneLinePass(TEXT("DynamicWindDebugJointRings"), DYNAMIC_WIND_FOCUS_MODE_JOINT_RING, PassParameters, FocusInstanceCount * MaxNumBones * RingSegments);
	}

	// Debug-only body properties, never read by the solver: the bone's own baked geometry, or its
	// outboard subtree when Body.UseAggregate is set.
	if (bDrawAreaRings)
	{
		FDynamicWindFocusBonePassParameters* PassParameters = GraphBuilder.AllocParameters<FDynamicWindFocusBonePassParameters>();
		FillVSParameters(PassParameters->VS);
		PassParameters->PS.RenderTargets[0] = Output.GetRenderTargetBinding();
		AddBoneLinePass(TEXT("DynamicWindDebugAreaRings"), DYNAMIC_WIND_FOCUS_MODE_AREA_RING, PassParameters, FocusInstanceCount * MaxNumBones * RingSegments);
	}

	if (bDrawMassRings)
	{
		FDynamicWindFocusBonePassParameters* PassParameters = GraphBuilder.AllocParameters<FDynamicWindFocusBonePassParameters>();
		FillVSParameters(PassParameters->VS);
		PassParameters->PS.RenderTargets[0] = Output.GetRenderTargetBinding();
		AddBoneLinePass(TEXT("DynamicWindDebugMassRings"), DYNAMIC_WIND_FOCUS_MODE_MASS_RING, PassParameters, FocusInstanceCount * MaxNumBones * RingSegments);
	}

	if (bDrawFreqHeat)
	{
		FDynamicWindFocusBonePassParameters* PassParameters = GraphBuilder.AllocParameters<FDynamicWindFocusBonePassParameters>();
		FillVSParameters(PassParameters->VS);
		PassParameters->PS.RenderTargets[0] = Output.GetRenderTargetBinding();
		AddBoneLinePass(TEXT("DynamicWindDebugFreqHeat"), DYNAMIC_WIND_FOCUS_MODE_FREQ_HEAT, PassParameters, FocusInstanceCount * MaxNumBones * RingSegments);
	}

	if (bDrawSettleHeat)
	{
		FDynamicWindFocusBonePassParameters* PassParameters = GraphBuilder.AllocParameters<FDynamicWindFocusBonePassParameters>();
		FillVSParameters(PassParameters->VS);
		PassParameters->PS.RenderTargets[0] = Output.GetRenderTargetBinding();
		AddBoneLinePass(TEXT("DynamicWindDebugSettleHeat"), DYNAMIC_WIND_FOCUS_MODE_SETTLE_HEAT, PassParameters, FocusInstanceCount * MaxNumBones * RingSegments);
	}
}

#endif
