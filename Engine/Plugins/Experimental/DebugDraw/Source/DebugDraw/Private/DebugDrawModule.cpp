// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DebugDrawModule.h"

#include "Algo/MaxElement.h"
#include "AutoRTFM.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "DebugDraw.h"
#include "DebugDrawCVarNames.h"
#include "DebugDrawInternal.h"
#include "DebugDrawViewExtension.h"
#include "Engine/Font.h"
#include "Engine/FontFace.h"
#include "Fonts/FontCache.h"
#include "Fonts/SlateFontInfo.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "HAL/LowLevelMemTracker.h"
#include "Interfaces/IPluginManager.h"
#include "Logging/LogMacros.h"
#include "ProfilingDebugging/CountersTrace.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Math/RotationMatrix.h"
#include "Math/ScaleMatrix.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Paths.h"
#include "Misc/ScopeRWLock.h"
#include "Modules/ModuleManager.h"
#include "RenderingThread.h"
#include "RHIFeatureLevel.h"
#include "SceneViewExtension.h"
#include "ShaderCore.h"
#include "Templates/UniquePtr.h"
#include "Textures/SlateShaderResource.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

#include <atomic>

DEFINE_LOG_CATEGORY(LogDebugDraw);

// LLM tag for the DebugDraw pool memory (line / triangle / glyph pools + label pool).
// The baked atlas RHI textures and font UObjects keep their own RHI / UObject tags.
LLM_DEFINE_TAG(DebugDraw);

// Forward declarations from DebugDrawLabelPool.cpp.
// Wired from StartupModule / ShutdownModule + OnEndFrame so EnqueueLabel drains to UE::DebugDraw::Text BEFORE the text-pool snapshot below.
namespace UE::DebugDraw
{
	void InitLabelPool();
	void ShutdownLabelPool();
	void DrainLabelPool_OnEndFrame();
}

// Per-frame submission counters published from OnEndFrame after the GT-side snapshot completes.
// All scopes / counters in this file follow the DbgDraw_ keyword convention for cross-pipeline grepping.
TRACE_DECLARE_INT_COUNTER(DbgDraw_Module_LinesPerFrame, TEXT("DbgDraw/Module/LinesSubmittedPerFrame"));
TRACE_DECLARE_INT_COUNTER(DbgDraw_Module_TrianglesPerFrame, TEXT("DbgDraw/Module/TrianglesSubmittedPerFrame"));
TRACE_DECLARE_INT_COUNTER(DbgDraw_Module_TextGlyphsPerFrame, TEXT("DbgDraw/Module/TextGlyphsSubmittedPerFrame"));

IMPLEMENT_MODULE(FDebugDrawModule, DebugDraw);

// =============================================================================
// UE.DebugDraw.* console variables - quick reference
// =============================================================================
//
// Primary / capacity (this file + DebugDrawCVarNames.h):
//   UE.DebugDraw.Enabled                     Primary kill switch. 0 disables all DebugDraw output.
//   UE.DebugDraw.AutoShrink                  Pool auto-shrink behavior (line / triangle / glyph pools).
//   UE.DebugDraw.MaxLines                    Capacity cap for the line pool (per tier).
//   UE.DebugDraw.MaxTriangles                Capacity cap for the triangle pool (per tier).
//   UE.DebugDraw.Text.MaxGlyphs              Capacity cap for the text glyph pool.
//
// Render-state knobs (DebugDrawViewExtension.cpp + DebugDrawCVarNames.h):
//   UE.DebugDraw.SortTranslucent             Back-to-front sort for the translucent tier.
//   UE.DebugDraw.TransparencyEnabled         Honor per-shape alpha (when off, every shape is opaque).
//   UE.DebugDraw.WorldDepthEnabled           Reroute WorldDepth -> AlwaysOnTop when 0 (cheap "draw everything on top").
//   UE.DebugDraw.SolidOutline                Edge-outline overlay on solid shapes.
//   UE.DebugDraw.SegmentMultiplier           Tessellation segment-count multiplier for curved shapes.
//   UE.DebugDraw.SphereMaxSides              Hard cap on Sphere wireframe segment count (UV grid is quadratic in N).
//
// Text pipeline (this file + DebugDrawCVarNames.h):
//   UE.DebugDraw.Text.Enabled                Text-path primary toggle.
//   UE.DebugDraw.Text.MaxDistance            Distance cull at submission time (cm). 0 disables.
//   UE.DebugDraw.Text.FontSize               Bake size for the bitmap glyph table. Changing requires ReBakeGlyphTable.
//   UE.DebugDraw.Text.WdTrSortThreshold      Glyph count below which WD-Translucent skips the back-to-front sort.
//   UE.DebugDraw.Text.LogStats               Per-frame submitted / culled / written telemetry. 0 = silent.
//   UE.DebugDraw.Text.ReBakeGlyphTable       Command. Re-runs the bake at the current FontSize. GT-only.
// =============================================================================

namespace UE::DebugDraw::Private
{
	//------------------------------------------------------------------------------------------
	// CVars

	// Sanity clamps.
	// 64M lines = 2 GB; 16M triangles = 768 MB.
	// Stops typos (e.g. 400000000) from requesting many-GB allocations that would crash or thrash the allocator.
	static constexpr int32 GMinPoolCount = 1024;
	static constexpr int32 GMaxLinesClamp = 64 * 1024 * 1024;
	static constexpr int32 GMaxTrianglesClamp = 16 * 1024 * 1024;
	// 4M glyphs * 56 B/slot * 3 tiers ~= 700 MB cap. Realistic ceiling for a debug pool that should not eat scene memory.
	static constexpr int32 GMaxTextGlyphsClamp = 4 * 1024 * 1024;

	// Defaults sized for headless / mobile / no-render footprint at module load:
	//   64K lines x 32 B x 3 tiers ~= 6 MB, 16K triangles x 48 B x 3 tiers ~= 2.3 MB. ~8.3 MB resident before submissions.
	// Auto-grows on overflow (next frame's resize bumps the cap to demand) and auto-shrinks after a sustained quiet
	// window when UE.DebugDraw.AutoShrink is on, never below the value captured at module init (see GInitialMax*).
	static int32 GMaxLines = 64 * 1024;
	static FAutoConsoleVariableRef CVarMaxLines(
		CVarNames::MaxLines,
		GMaxLines,
		TEXT("Maximum number of debug lines that can be submitted per frame.\n")
		TEXT("Excess are dropped (until the auto-grow on overflow kicks in next frame).\n")
		TEXT("Default 64K (~2 MB pool per tier).\n")
		TEXT("Auto-grows on overflow up to the [1024, 64M] clamp; requests outside the range are silently clamped.\n")
		TEXT("Resize takes effect at the next frame boundary.\n")
		TEXT("Auto-shrinks back down after a quiet window when UE.DebugDraw.AutoShrink is enabled, but never below the value captured at module init."),
		ECVF_Default);

	static int32 GMaxTriangles = 16 * 1024;
	static FAutoConsoleVariableRef CVarMaxTriangles(
		CVarNames::MaxTriangles,
		GMaxTriangles,
		TEXT("Maximum number of debug triangles that can be submitted per frame.\n")
		TEXT("Excess are dropped (until the auto-grow on overflow kicks in next frame).\n")
		TEXT("Default 16K (~768 KB pool per tier).\n")
		TEXT("Used by SolidBox, Mesh, and filled polygons.\n")
		TEXT("Auto-grows on overflow up to the [1024, 16M] clamp.\n")
		TEXT("Resize takes effect at the next frame boundary.\n")
		TEXT("Auto-shrinks back down after a quiet window when UE.DebugDraw.AutoShrink is enabled, but never below the value captured at module init."),
		ECVF_Default);

	// Default 16K text glyphs per tier ~= 880 KB per tier ~= 2.6 MB across three tiers - same shape as triangle pool.
	// One Text() call produces N glyph records; a 20-char label adds 20 records.
	// Auto-grow on overflow up to GMaxTextGlyphsClamp; auto-shrink reclaims when sustained.
	static int32 GMaxTextGlyphs = 16 * 1024;
	static FAutoConsoleVariableRef CVarTextMaxGlyphs(
		CVarNames::TextMaxGlyphs,
		GMaxTextGlyphs,
		TEXT("Maximum number of debug text glyphs (one glyph = one character) that can be submitted per frame.\n")
		TEXT("Default 16K (~880 KB pool per tier).\n")
		TEXT("Each Text() call emits one record per character.\n")
		TEXT("Auto-grows on overflow up to the [1024, 4M] clamp; resize takes effect at the next frame boundary.\n")
		TEXT("Auto-shrinks back down after a quiet window when UE.DebugDraw.AutoShrink is enabled, but never below the value captured at module init."),
		ECVF_Default);

	// Snapshot of GMax* at StartupModule, used as the auto-shrink floor. 0 until StartupModule runs (TickAutoShrink falls back to GMinPoolCount).
	static int32 GInitialMaxLines = 0;
	static int32 GInitialMaxTriangles = 0;
	static int32 GInitialMaxTextGlyphs = 0;

	// Primary enable for the text path. Independent of UE.DebugDraw.Enabled so users can keep shapes but suppress labels.
	static int32 GTextEnabled = 1;
	static FAutoConsoleVariableRef CVarTextEnabled(
		CVarNames::TextEnabled,
		GTextEnabled,
		TEXT("Toggle for the UE::DebugDraw::Text() submission path.\n")
		TEXT("   1 (default) = Text() submissions are accepted.\n")
		TEXT("   0 = every Text() call returns immediately at the source-level cull.\n")
		TEXT("Use to suppress noisy labels without disabling the rest of the debug pipeline."),
		ECVF_Default);

	// Optional distance sanity-guard. Disabled by default; the keep-nearest budget (UE.DebugDraw.Label.MaxPerFrame) is
	// the primary cap.
	static float GTextMaxDistance = 0.0f;
	static FAutoConsoleVariableRef CVarTextMaxDistance(
		CVarNames::TextMaxDistance,
		GTextMaxDistance,
		TEXT("Optional sanity ceiling (UE cm) on world distance from the primary view origin for Text() submissions.\n")
		TEXT("Default 0 (disabled): the keep-nearest budget (UE.DebugDraw.Label.MaxPerFrame) adaptively decides what renders.\n")
		TEXT("Set to a positive value to enforce a hard distance cull at the entry point on top of the budget."),
		ECVF_Default);

	// Body text height in screen pixels. Used at bake time to size the BITMAP atlas entries (the path bakes
	// a bitmap atlas, not an SDF / MTSDF - see DoBakeGlyphTable_GT where bEnableDistanceFieldRendering is off).
	// Read once at module init; runtime changes require a ReBakeGlyphTable() call.
	// 9 px matches the engine's default debug small-font height.
	static int32 GTextFontSize = 9;
	static FAutoConsoleVariableRef CVarTextFontSize(
		CVarNames::TextFontSize,
		GTextFontSize,
		TEXT("Body text height in display pixels at which the BITMAP glyph atlas is baked.\n")
		TEXT("Default 9 (matches GEngine->GetSmallFont()).\n")
		TEXT("This is bitmap rasterization, not SDF / MTSDF: rendering at a different ScreenSizePx than the bake produces aliasing / minification artifacts.\n")
		TEXT("Pick the bake size to match the typical on-screen size; raise / re-bake for HUDs that scale up.\n")
		TEXT("Read once at StartupModule / OnPostEngineInit; runtime changes do not re-bake automatically.\n")
		TEXT("Use the UE.DebugDraw.Text.ReBakeGlyphTable console command to apply a new size without restarting."),
		ECVF_Default);

	// Below this glyph count, WD-Translucent text skips the back-to-front camera-distance sort.
	// Tiny WD-Tr label sets render in submission order, which is close enough to correct for alpha-blend at low counts.
	static int32 GTextWdTrSortThreshold = 64;
	static FAutoConsoleVariableRef CVarTextWdTrSortThreshold(
		CVarNames::TextWdTrSortThreshold,
		GTextWdTrSortThreshold,
		TEXT("Glyph count below which WorldDepth-Translucent text skips the back-to-front camera sort.\n")
		TEXT("Default 64.\n")
		TEXT("At low counts the visual difference from submission-order rendering is negligible and the sort cost (~150-200 us per 16K glyphs) is wasted."),
		ECVF_Default);

	// Per-frame stats for UE::DebugDraw::Text submissions: how many landed, how many got culled, where they ended up.
	// Emits one log line per frame from OnEndFrame when non-zero activity is detected.
	static int32 GTextLogStats = 0;
	static FAutoConsoleVariableRef CVarTextLogStats(
		CVarNames::TextLogStats,
		GTextLogStats,
		TEXT("If non-zero, logs UE::DebugDraw::Text() submission stats per frame: submitted / source-culled / dist-culled / frustum-culled / overflowed / written.\n")
		TEXT("Use to confirm submission is reaching the GPU pool when nothing renders in the viewport."),
		ECVF_Default);

	// Stats counters consumed by the GTextLogStats CVar. Updated by Text() (any thread) and read+reset at OnEndFrame (game thread).
	// Relaxed atomics are sufficient - readings are snapshot-style telemetry, not load-bearing for correctness.
	struct FTextStatsCounters
	{
		std::atomic<int32> Submitted{ 0 };
		std::atomic<int32> SourceCulled{ 0 };  // GTextEnabled / IsEnabled() / unbaked / empty text
		std::atomic<int32> DistanceCulled{ 0 };
		std::atomic<int32> FrustumCulled{ 0 };
		std::atomic<int32> Overflowed{ 0 };    // pool fetch_add overran capacity
		std::atomic<int32> GlyphsWritten{ 0 }; // glyph records actually placed in the pool
	};
	static FTextStatsCounters GTextStats;

	// Auto-shrink companion to the auto-grow on overflow.
	// A transient one-frame spike drives auto-grow up to peak demand; without auto-shrink the pool stays oversized
	// for the rest of the process. When on (default), OnEndFrame tracks per-pool peak demand across a sliding window;
	// if the window expires with no overflow, the CVar shrinks to ceil(peak * ShrinkHeadroom).
	// Disable to lock pools at their high-water mark for predictable memory after a deliberate sizing pass.
	static int32 GAutoShrink = 1;
	static FAutoConsoleVariableRef CVarAutoShrink(
		CVarNames::AutoShrink,
		GAutoShrink,
		TEXT("Auto-shrink the debug-draw pools after sustained low demand.\n")
		TEXT("   0 = disable shrink so pools only grow.\n")
		TEXT("   1 (default) = a 180-frame quiet window (3 s at 60 fps) with no overflow trims MaxLines / MaxTriangles / Text.MaxGlyphs back to ceil(peak * 1.5)."),
		ECVF_Default);

	static int32 GEnabled = 1;
	static FAutoConsoleVariableRef CVarEnabled(
		CVarNames::Enabled,
		GEnabled,
		TEXT("Primary toggle for the DebugDraw system.\n")
		TEXT("   0 = disables submission and rendering."),
		ECVF_Cheat | ECVF_Default);

	bool IsEnabled()
	{
		// GMaxRHIFeatureLevel because submission has no view context; an editor mobile preview leaves it at the desktop max, so
		// previews are dropped by the render-side gate in FDebugDrawViewExtension::PostRenderViewFamily_RenderThread instead.
		return GEnabled != 0 && AreShadersSupported(GMaxRHIFeatureLevel);
	}

	//------------------------------------------------------------------------------------------
	// Performance / quality knobs

	// Multiplier applied to the segment count of every shape decomposition (Sphere, Cylinder, Capsule, Cone, Circle, and their Solid* counterparts)
	// plus the hardcoded sides/lat counts in Capsule and SolidCapsule.
	// Clamped to a per-shape minimum (4 or 3) so degenerate geometry never reaches the GPU.
	// Tradeoff: roundness of curved shapes vs line/triangle pool pressure.
	// Affects all callers uniformly.
	//
	// Pool-pressure note: each curved shape decomposes to O(N x Segments) primitives (Sphere -> ~3 x Segments lines
	// for the wire path, ~Segments x Segments triangles for the solid path; Capsule similarly) before any caller-side
	// multiplier. Realistic crowd / nav debug logs of 200-500 capsules + spheres per frame at default Segments can
	// saturate the line pool; if UE.DebugDraw.MaxLines overflow warnings start appearing, dial this CVar down
	// (0.5 typically halves the line count with mild visual loss) before raising the pool capacity.
	// Until a GPU-instanced template path ships for spheres/capsules/etc, this CVar is the primary lever for shape-dense scenes.
	static float GSegmentMultiplier = 1.0f;
	static FAutoConsoleVariableRef CVarSegmentMultiplier(
		CVarNames::SegmentMultiplier,
		GSegmentMultiplier,
		TEXT("Multiplier for the segment count of curved shapes (sphere, cylinder, capsule, cone, circle, and Solid* variants).\n")
		TEXT("Default 1.0; set to 0.5 to halve segment counts, 0.25 to quarter.\n")
		TEXT("Clamped to a per-shape minimum so geometry stays valid.\n")
		TEXT("Reduces the line and triangle pool pressure at the cost of round-shape fidelity.\n")
		TEXT("Each curved shape costs O(N x Segments) primitives; in shape-dense scenes (many capsules / spheres per frame) lower this before raising MaxLines / MaxTriangles."),
		ECVF_Cheat | ECVF_Default);

	// Hard cap on Sphere segment count (UV grid is quadratic in N).
	// Applied AFTER GSegmentMultiplier so this is a true ceiling - it suppresses upward scaling for spheres specifically.
	// Sphere geometry cost: wireframe = N x N x 2 lines, solid = N x (N/2) x 2 triangles. Cap applies to both via UE::DebugDraw::Sphere and UE::DebugDraw::SolidSphere.
	// Examples: 8 -> 128 lines/sphere (tighter pool budget), 16 -> 512, 32 -> 2048.
	// Clamped at runtime to >= MinCircleSides so a misconfigured very-low value does not break geometry.
	static int32 GSphereMaxSides = 12;
	static FAutoConsoleVariableRef CVarSphereMaxSides(
		CVarNames::SphereMaxSides,
		GSphereMaxSides,
		TEXT("Hard cap on Sphere segment count (UV grid).\n")
		TEXT("Sphere geometry scales quadratically in Segments (wireframe: N x N x 2 lines; solid: N x (N/2) x 2 triangles).\n")
		TEXT("Use 8 for tighter pool budget, 16+ to relax.\n")
		TEXT("Applied to both UE::DebugDraw::Sphere (wireframe) and UE::DebugDraw::SolidSphere (solid; NumLat caps at N/2 to preserve 2:1 longitude:latitude aspect).\n")
		TEXT("Applied AFTER UE.DebugDraw.SegmentMultiplier so this is a true ceiling.\n")
		TEXT("Clamped at runtime to >= 4 so geometry stays valid."),
		ECVF_Cheat | ECVF_Default);

	// When 0, every submitted color has its alpha forced to 255 at submission time.
	// All primitives route to WD-Opaque (or AlwaysOnTop, depending on EDepthTest), eliminating the WD-Translucent triangle and line passes entirely
	// - no sort, no sort-array memcpy, no double-emission benefit (the second-emit copy then fails depth-write self-occlusion and costs ~nothing).
	// Visual cost: translucent shapes go fully opaque.
	static int32 GTransparencyEnabled = 1;
	static FAutoConsoleVariableRef CVarTransparencyEnabled(
		CVarNames::TransparencyEnabled,
		GTransparencyEnabled,
		TEXT("Toggle alpha transparency on DebugDraw submissions.\n")
		TEXT("   1 (default) = honor submitted alpha.\n")
		TEXT("   0 = clamp every primitive's alpha to 255 at submission.\n")
		TEXT("Routes everything through the opaque tier, skipping the translucent sort + copy + render passes.\n")
		TEXT("Use to measure the WD-Tr pass cost or to clean up over-cluttered alpha-blended playback."),
		ECVF_Cheat | ECVF_Default);

	// When 0, all primitives submitted with EDepthTest::WorldDepth are rerouted to AlwaysOnTop.
	// The view extension's FCopySceneDepth fullscreen pass is skipped entirely (no depth attachment allocated), and the WD-{Op,Tr} render passes collapse into the AOT pass.
	// Visual cost: shapes no longer occlude behind world geometry.
	static int32 GWorldDepthEnabled = 1;
	static FAutoConsoleVariableRef CVarWorldDepthEnabled(
		CVarNames::WorldDepthEnabled,
		GWorldDepthEnabled,
		TEXT("Toggle WorldDepth-tier occlusion against scene depth.\n")
		TEXT("   1 (default) = primitives marked WorldDepth respect the scene depth buffer.\n")
		TEXT("   0 = reroute every primitive to AlwaysOnTop (post-PP overlay).\n")
		TEXT("Skips the depth-copy fullscreen pass and the depth attachment allocation.\n")
		TEXT("Shapes will draw on top of world geometry regardless of their submitted depth intent."),
		ECVF_Cheat | ECVF_Default);

	// When 0, Solid*-functions skip the auto-emitted wireframe outline.
	// The outline is alpha=255 regardless of fill alpha so it always draws to WD-Opaque lines and never participates in translucent sorting.
	// Saves tens of thousands of line entries in solid-heavy scenes (e.g. SolidSphere at 24 segments emits 72 outline lines on top of the fill).
	static int32 GSolidOutline = 1;
	static FAutoConsoleVariableRef CVarSolidOutline(
		CVarNames::SolidOutline,
		GSolidOutline,
		TEXT("Toggle the auto-emitted wireframe outline on Solid* shapes.\n")
		TEXT("   1 (default) = SolidBox/Sphere/Cylinder/Capsule/Cone/Circle emit a wireframe outline (alpha clamped opaque) on top of the fill.\n")
		TEXT("   0 = skip the outline emission.\n")
		TEXT("Significant line-pool savings when solid shapes dominate; the silhouette will rely on the fill color alone (low-alpha fills may blend into the background)."),
		ECVF_Cheat | ECVF_Default);

	//------------------------------------------------------------------------------------------
	// Shape geometry constants
	//
	// Centralized to avoid magic numbers scattered through the shape implementations and to keep
	// the per-shape minimum segment counts (below which decompositions degenerate into invalid
	// geometry) in one place.

	// Full circle / half circle / quarter circle in radians.
	static constexpr float FullCircleRadians = 2.0f * UE_PI;

	// Alpha clamp for outline lines auto-emitted by Solid* helpers; outlines render opaque regardless of submitted fill alpha.
	static constexpr uint8 OpaqueAlpha = 255;

	// Default per-shape minimum segment counts.
	// Below these, the decomposition produces degenerate geometry (zero-area tris, missing rim, etc.).
	// ScaleSegments clamps to these.
	static constexpr int32 MinCircleSides = 4;       // Sphere great circles, Cylinder rims, Cone, Circle, SolidCircle.
	static constexpr int32 MinSphereLatBands = 3;    // SolidSphere latitude bands (Segments / 2 with a floor).
	static constexpr int32 MinHalfCircleSides = 2;   // AddHalfCircleBatched / AddCircleBatched lower bound.
	static constexpr int32 DefaultCapsuleSides = 16; // Capsule rim segment count default fed into ScaleSegments; ScaleSegments still floors at MinCircleSides.

	static constexpr int32 BoxEdgeCount = 12;
	static constexpr int32 BoxTriangleCount = 12;

	// Point cross: three orthogonal axis lines through the position.
	static constexpr int32 PointAxisCount = 3;

	// Triangle index stride for index-buffer iteration.
	static constexpr int32 TriangleIndexStride = 3;

	// Submitted thickness of 0.0 means "snap to a 1-pixel line" in the line shader; used for the auto-emitted
	// outlines and hairline-thin overlays where thickness has no semantic meaning.
	static constexpr float HairlineThickness = 0.0f;

	// Apply SegmentMultiplier to a shape's segment count.
	static int32 ScaleSegments(const int32 Segments, const int32 MinSegments = MinCircleSides)
	{
		const float Scaled = static_cast<float>(Segments) * GSegmentMultiplier;
		return FMath::Max(static_cast<int32>(Scaled), MinSegments);
	}

	//------------------------------------------------------------------------------------------
	// Unit-circle table cache
	//
	// Per-shape decompositions (Cylinder / Sphere / Capsule / Cone / Circle and Solid* variants) repeat the same
	// FMath::SinCos(Step * i) every frame; profiling on cylinder-heavy scenes showed it as the dominant cost.
	// Distinct segment counts are bounded and small (< ~100 in realistic projects). Cache (Cos, Sin) pairs keyed
	// by Segments, build once, amortize for the process lifetime. ~8 bytes per segment per entry.
	//
	// Threading:
	// - Hot path lock-free: GUnitCircleFastPath[Segments] holds an atomic ptr loaded with acquire; non-null means
	//   "fully built". Avoids the SRW reader-count atomic traffic that became visible (~1.3%) once trig cost was removed.
	// - Cold path takes a write lock, builds into a heap-allocated TArray (TUniquePtr keeps the address stable
	//   across TMap rehashes), then publishes the pointer to the fast-path slot with release.
	// - Slow fallback (Segments > MaxFastPathSegments) keeps the FRWLock + TMap behavior. Realistic decompositions
	//   stay well under the cap (typical Segments < 64; SegmentMultiplier=2.0 x SolidCapsule's 4*NumLat is < 1024).

	static constexpr int32 MaxFastPathSegments = 2048;
	static std::atomic<const TArray<FVector2f>*> GUnitCircleFastPath[MaxFastPathSegments + 1] = {};

	static FRWLock GUnitCircleLock;
	static TMap<int32, TUniquePtr<TArray<FVector2f>>> GUnitCircleCache;

	TConstArrayView<FVector2f> GetUnitCircleTable(const int32 Segments)
	{
		check(Segments >= 1);
		// AutoRTFM::Open: the cache is process-global state, not transactional. Same pattern as ReserveLineSlots.
		// Return a raw pointer (not TConstArrayView) - AutoRTFM only supports fundamental types and raw pointers
		// across the open->closed boundary; TConstArrayView trips a static_assert in shipping builds.
		const TArray<FVector2f>* const Table = AutoRTFM::Open([Segments]() -> const TArray<FVector2f>*
			{
				// Fast path: lock-free atomic-pointer load.
				// Acquire pairs with the release store on the build side; a non-null pointer means the array contents are fully visible.
				if (Segments <= MaxFastPathSegments)
				{
					if (const TArray<FVector2f>* Existing = GUnitCircleFastPath[Segments].load(std::memory_order_acquire))
					{
						return Existing;
					}
				}

				// Slow path: build under write lock and publish.
				// Re-check the map (and the fast path slot) under the lock so concurrent first-misses cooperate instead of double-building.
				FWriteScopeLock Write(GUnitCircleLock);
				TUniquePtr<TArray<FVector2f>>& Slot = GUnitCircleCache.FindOrAdd(Segments);
				if (!Slot)
				{
					Slot = MakeUnique<TArray<FVector2f>>();
					Slot->SetNumUninitialized(Segments + 1);
					const float Step = FullCircleRadians / static_cast<float>(Segments);
					for (int32 i = 0; i < Segments; ++i)
					{
						float S, C;
						FMath::SinCos(&S, &C, Step * static_cast<float>(i));
						(*Slot)[i] = FVector2f(C, S);
					}
					// Wrap entry: mirror Slot[0] so closing-edge reads Values[i + 1] are bit-exact (not fp-drift Cos/Sin(2*PI)).
					(*Slot)[Segments] = (*Slot)[0];

					// Publish to the fast path with release semantics so subsequent acquire-loads see the fully-built array.
					// The TUniquePtr inside the TMap keeps the inner TArray's address stable across map rehashes, so the published pointer remains valid for the process lifetime.
					if (Segments <= MaxFastPathSegments)
					{
						GUnitCircleFastPath[Segments].store(Slot.Get(), std::memory_order_release);
					}
				}
				return Slot.Get();
			});
		return *Table;
	}

	// Mutate (Depth, Color) at submission boundary to honor ForceOpaque / WorldDepthEnabled.
	// Called from Line() and Triangle() so every primitive routed through the public API is covered,
	// including the auto-emitted Solid* outlines (which already force alpha to 255 - idempotent for those).
	static void ApplySubmissionOverrides(EDepthTest& InOutDepth, FColor& InOutColor)
	{
		if (GTransparencyEnabled == 0)
		{
			InOutColor.A = OpaqueAlpha;
		}

		if (GWorldDepthEnabled == 0)
		{
			InOutDepth = EDepthTest::AlwaysOnTop;
		}
	}

	//------------------------------------------------------------------------------------------
	// Pool

	static FLinePool GLinePools[static_cast<int32>(EPoolTier::Count)];
	static FTrianglePool GTrianglePools[static_cast<int32>(EPoolTier::Count)];
	static FTextGlyphPool GTextGlyphPools[static_cast<int32>(EPoolTier::Count)];
	static FFrameData_RT GFrameData_RT;

	static EPoolTier RouteTier(const EDepthTest Depth, const FColor& Color)
	{
		if (Depth == EDepthTest::AlwaysOnTop)
		{
			return EPoolTier::AlwaysOnTop;
		}
		return Color.A == 255 ? EPoolTier::WorldDepthOpaque : EPoolTier::WorldDepthTranslucent;
	}

	FLinePool& GetLinePool(EPoolTier Tier)
	{
		return GLinePools[static_cast<int32>(Tier)];
	}

	FTrianglePool& GetTrianglePool(EPoolTier Tier)
	{
		return GTrianglePools[static_cast<int32>(Tier)];
	}

	FTextGlyphPool& GetTextGlyphPool(EPoolTier Tier)
	{
		return GTextGlyphPools[static_cast<int32>(Tier)];
	}

	FFrameData_RT& GetFrameData_RT()
	{
		return GFrameData_RT;
	}

	void FLinePool::Init(const int32 MaxLines)
	{
		Storage.SetNumUninitialized(MaxLines);
		WriteCursor.store(0, std::memory_order_relaxed);
		bOverflowed.store(0, std::memory_order_relaxed);
	}

	void FLinePool::Reset()
	{
		WriteCursor.store(0, std::memory_order_relaxed);
		bOverflowed.store(0, std::memory_order_relaxed);
	}

	int32 FLinePool::Snapshot(TArray<FGpuLine>& OutLines)
	{
		// Relaxed: synchronization with writers is provided by the OnEndFrame GT-drain barrier (see DebugDraw.h).
		const int32 Claimed = WriteCursor.load(std::memory_order_relaxed);
		const int32 Count = FMath::Min(Claimed, Storage.Num());
		if (Count > 0)
		{
			OutLines.SetNumUninitialized(Count);
			// StreamingMemcpy: write-once destination, non-temporal store, no cache-line pollution of the GT working set.
			FMemory::StreamingMemcpy(OutLines.GetData(), Storage.GetData(), Count * sizeof(FGpuLine));
		}
		return Count;
	}

	void FTrianglePool::Init(const int32 MaxTriangles)
	{
		Storage.SetNumUninitialized(MaxTriangles);
		WriteCursor.store(0, std::memory_order_relaxed);
		bOverflowed.store(0, std::memory_order_relaxed);
	}

	void FTrianglePool::Reset()
	{
		WriteCursor.store(0, std::memory_order_relaxed);
		bOverflowed.store(0, std::memory_order_relaxed);
	}

	int32 FTrianglePool::Snapshot(TArray<FGpuTriangle>& OutTriangles)
	{
		const int32 Claimed = WriteCursor.load(std::memory_order_relaxed);
		const int32 Count = FMath::Min(Claimed, Storage.Num());
		if (Count > 0)
		{
			OutTriangles.SetNumUninitialized(Count);
			FMemory::StreamingMemcpy(OutTriangles.GetData(), Storage.GetData(), Count * sizeof(FGpuTriangle));
		}
		return Count;
	}

	void FTextGlyphPool::Init(const int32 MaxGlyphs)
	{
		Storage.SetNumUninitialized(MaxGlyphs);
		WriteCursor.store(0, std::memory_order_relaxed);
		bOverflowed.store(0, std::memory_order_relaxed);
	}

	void FTextGlyphPool::Reset()
	{
		WriteCursor.store(0, std::memory_order_relaxed);
		bOverflowed.store(0, std::memory_order_relaxed);
	}

	int32 FTextGlyphPool::Snapshot(TArray<FGpuTextGlyph>& OutGlyphs)
	{
		const int32 Claimed = WriteCursor.load(std::memory_order_relaxed);
		const int32 Count = FMath::Min(Claimed, Storage.Num());
		if (Count > 0)
		{
			OutGlyphs.SetNumUninitialized(Count);
			FMemory::StreamingMemcpy(OutGlyphs.GetData(), Storage.GetData(), Count * sizeof(FGpuTextGlyph));
		}
		return Count;
	}

	//------------------------------------------------------------------------------------------
	// View-projection matrix double-buffer for the game-thread frustum cull (Text() / FLabelPool).
	//
	// std::atomic<FMatrix44f> at 64 bytes is not lock-free on x64; using it would silently fall back to a mutex.
	// Two FMatrix44f slots + an atomic int32 index gives tear-free reads/writes without locking.

	static FMatrix44f GCachedViewProjMatrices[2] = { FMatrix44f::Identity, FMatrix44f::Identity };
	static FVector3f GCachedViewOrigins[2] = { FVector3f::ZeroVector, FVector3f::ZeroVector };
	static int32 GCachedActiveViewCounts[2] = { 0, 0 };
	alignas(PLATFORM_CACHE_LINE_SIZE) static std::atomic<int32> GCachedViewProjIdx{ 0 };

	void PublishViewProj_RT(const FMatrix44f& NewMatrix, const FVector3f& NewViewOrigin, const int32 ActiveViewCount)
	{
		// Writer (render thread). Single-writer assumption: PostRenderViewFamily_RenderThread is serial per family.
		const int32 WriteIdx = 1 - GCachedViewProjIdx.load(std::memory_order_relaxed);
		GCachedViewProjMatrices[WriteIdx] = NewMatrix;
		GCachedViewOrigins[WriteIdx] = NewViewOrigin;
		GCachedActiveViewCounts[WriteIdx] = ActiveViewCount;
		// Release publishes the slot writes (matrix + origin + count) before the index swap so acquire-readers always see a consistent triple.
		GCachedViewProjIdx.store(WriteIdx, std::memory_order_release);
	}

	FMatrix44f ReadViewProj_GT()
	{
		const int32 ReadIdx = GCachedViewProjIdx.load(std::memory_order_acquire);
		return GCachedViewProjMatrices[ReadIdx];
	}

	FVector3f ReadViewOrigin_GT()
	{
		const int32 ReadIdx = GCachedViewProjIdx.load(std::memory_order_acquire);
		return GCachedViewOrigins[ReadIdx];
	}

	int32 ReadActiveViewCount_GT()
	{
		const int32 ReadIdx = GCachedViewProjIdx.load(std::memory_order_acquire);
		return GCachedActiveViewCounts[ReadIdx];
	}

	int32 GetTextWdTrSortThreshold()
	{
		return GTextWdTrSortThreshold;
	}

	//------------------------------------------------------------------------------------------
	// Glyph table.
	// Baked once at module init; the runtime hot path treats the table as immutable.

	static FSdfGlyphFontAtlasData GGlyphTable[GlyphTableSize] = {};
	// Per-glyph horizontal advance in pixels at the bake font size. Captured from FShapedGlyphEntry::XAdvance so
	// spacing matches the typographic advance instead of BearingX + Width (which is off for italic / wide glyphs).
	static int16 GGlyphAdvanceX[GlyphTableSize] = {};
	static TArray<FTextureRHIRef> GPinnedAtlasPages;
	static std::atomic<bool> GGlyphTableBaked{ false };
	static FSdfGlyphFontAtlasData GPlaceholderGlyph{};
	// Strong refs to the runtime UFont / UFontFace built by the bake.
	// AddToRoot keeps them alive for the module's lifetime; ShutdownModule calls RemoveFromRoot.
	static TObjectPtr<UFont> GRuntimeBitmapFont = nullptr;
	static TObjectPtr<UFontFace> GRuntimeBitmapFace = nullptr;

	const FSdfGlyphFontAtlasData& GetGlyphTableEntry(const TCHAR Codepoint)
	{
		// Compare in int32 so the upper-bound check is correct even if GlyphTableSize ever grows past the signed-TCHAR range
		// (wchar_t = signed int32 on Linux; static_cast<TCHAR>(>=32768) would wrap negative and silently accept out-of-bounds indices).
		// Lower-bound guard catches negative codepoints from extended-Latin-1 text on signed-TCHAR platforms.
		const int32 Index = Codepoint;
		if (Index >= 0 && Index < GlyphTableSize && GGlyphTable[Index].Valid)
		{
			return GGlyphTable[Index];
		}
		// Out-of-range or invalid entries fall back to the placeholder slot. The bake substitutes '?' for it
		// when available; otherwise it stays zero-initialized and the hot path silently drops the glyph.
		return GPlaceholderGlyph;
	}

	bool IsGlyphTableBaked()
	{
		return GGlyphTableBaked.load(std::memory_order_acquire);
	}

	TConstArrayView<FTextureRHIRef> GetPinnedAtlasPages()
	{
		return GPinnedAtlasPages;
	}

	//------------------------------------------------------------------------------------------
	// Bake-time helpers (game thread only). The bake walks ASCII Latin-1 once, populates GGlyphTable, and pins
	// the FTextureRHIRef for every atlas page touched so the runtime renderer can bind without going back to Slate.

	// Resolve the FTextureRHIRef backing a Slate atlas page. Mirrors SlateRHIRenderingPolicy's cast pattern;
	// safe iff the active renderer uses FTextureRHIRef-backed font textures (only shipped runtime path).
	static FTextureRHIRef ResolveAtlasPageTexture(FSlateShaderResource* Resource)
	{
		if (!Resource)
		{
			return nullptr;
		}
		if (Resource->GetType() != ESlateShaderResource::NativeTexture)
		{
			return nullptr;
		}
		// FSlateRHITextureResource and its kin all derive from TSlateTexture<FTextureRHIRef>; the typed accessor
		// returns a reference to the underlying RHI handle.
		return static_cast<TSlateTexture<FTextureRHIRef>*>(Resource)->GetTypedResource();
	}

	// Run the bake on the game thread. Returns true on success (at least the placeholder glyph resolved).
	static bool BakeGlyphTable_GT()
	{
		check(IsInGameThread());

		// -nullrhi / dedicated server / rendering-less commandlets: skip the bake entirely.
		// FSlateApplication and the Slate renderer can still be initialized in -nullrhi (FSlateNullRenderer),
		// but the atlas-page FSlateShaderResource objects are not TSlateTexture<FTextureRHIRef>-derived in that configuration.
		// The text path is render-only, so without a real RHI there is nothing useful to bake; let Text() no-op.
		if (!FApp::CanEverRender())
		{
			UE_LOGF(LogDebugDraw, Log, "%hs: rendering disabled (CanEverRender == false; -nullrhi / server / commandlet); skipping bake. Text() will no-op.", __FUNCTION__);
			return false;
		}

		if (!FSlateApplication::IsInitialized())
		{
			UE_LOGF(LogDebugDraw, Log, "%hs: FSlateApplication not initialized; deferring glyph bake.", __FUNCTION__);
			return false;
		}

		FSlateRenderer* Renderer = FSlateApplication::Get().GetRenderer();
		if (!Renderer)
		{
			UE_LOGF(LogDebugDraw, Log, "%hs: SlateRenderer not available; deferring glyph bake.", __FUNCTION__);
			return false;
		}
		const TSharedRef<FSlateFontCache> FontCache = Renderer->GetFontCache();

		// Construct a transient bitmap-mode UFont at runtime by duplicating Roboto Regular and flipping
		// bEnableDistanceFieldRendering off. Trades SDF crispness at variable display sizes for a synchronous
		// bake path that does not depend on Slate's MSDF project gates (UUserInterfaceSettings + per-face flags
		// + UI.SlateSDFText.RasterizationMode); none default to enabled on shipped engine fonts.
		if (!GRuntimeBitmapFont)
		{
			// 1. Source face: load Roboto Regular to grab its TTF data.
			UObject* SourceFaceObj = LoadObject<UObject>(nullptr, TEXT("/Engine/EngineFonts/Faces/RobotoRegular.RobotoRegular"));
			UFontFace* SourceFace = Cast<UFontFace>(SourceFaceObj);
			if (!SourceFace)
			{
				UE_LOGF(LogDebugDraw, Warning, "%hs: failed to load /Engine/EngineFonts/Faces/RobotoRegular as UFontFace; Text() will no-op.", __FUNCTION__);
				return false;
			}

			// 2. Build the runtime UFontFace as a duplicate of Roboto Regular WITHOUT distance-field rendering.
			// Bitmap rasterization path - Slate's standard GetShapedGlyphFontAtlasData synchronously rasterizes
			// glyphs into a per-face atlas page on first request, no async worker dance. Trade-off vs MSDF:
			// the atlas is sized at the configured pixel size and text aliases / blurs when the on-screen size
			// differs from the bake size. For variable-distance debug labels this is a visible quality hit but
			// the atlas is guaranteed to be populated when we sample.
			GRuntimeBitmapFace = NewObject<UFontFace>(GetTransientPackage(), TEXT("DebugDrawBitmapFace"));
			GRuntimeBitmapFace->SourceFilename = SourceFace->SourceFilename;
			GRuntimeBitmapFace->Hinting = SourceFace->Hinting;
			GRuntimeBitmapFace->LoadingPolicy = SourceFace->LoadingPolicy;
			GRuntimeBitmapFace->LayoutMethod = SourceFace->LayoutMethod;
			// Copy the raw TTF bytes into a fresh non-const FFontFaceData. Source returns FFontFaceDataConstRef
			// which is not assignable to the non-const FFontFaceDataRef member; copying lets us own a writable
			// reference, and the underlying TTF bytes are small (<300 KB for Roboto Regular).
			{
				TArray<uint8> CopiedData = SourceFace->GetFontFaceData()->GetData();
				GRuntimeBitmapFace->FontFaceData = FFontFaceData::MakeFontFaceData(MoveTemp(CopiedData));
			}
			GRuntimeBitmapFace->bEnableDistanceFieldRendering = false; // Bitmap mode.
			GRuntimeBitmapFace->PostLoad();

			// 3. Wrap the runtime face in a transient UFont configured as a runtime composite.
			GRuntimeBitmapFont = NewObject<UFont>(GetTransientPackage(), TEXT("DebugDrawBitmapFont"));
			GRuntimeBitmapFont->FontCacheType = EFontCacheType::Runtime;
			FCompositeFont& CompositeFont = GRuntimeBitmapFont->GetMutableInternalCompositeFont();
			CompositeFont.DefaultTypeface.Fonts.Reset();
			FTypefaceEntry& Entry = CompositeFont.DefaultTypeface.Fonts.AddDefaulted_GetRef();
			Entry.Name = TEXT("Default");
			Entry.Font = FFontData(GRuntimeBitmapFace.Get(), /*SubFaceIndex*/ 0);

			// Root the runtime objects so GC cannot collect them; ShutdownModule pairs the RemoveFromRoot calls.
			GRuntimeBitmapFont->AddToRoot();
			GRuntimeBitmapFace->AddToRoot();
		}

		const FSlateFontInfo FontInfo(GRuntimeBitmapFont.Get(), GTextFontSize);
		const FFontOutlineSettings OutlineSettings;

		// Re-bake: unpublish before mutating so concurrent Text() readers do not observe partial table state.
		GGlyphTableBaked.store(false, std::memory_order_release);

		for (int32 i = 0; i < GlyphTableSize; ++i)
		{
			GGlyphTable[i] = FSdfGlyphFontAtlasData{};
			GGlyphAdvanceX[i] = 0;
		}
		GPinnedAtlasPages.Reset();
		GPlaceholderGlyph = FSdfGlyphFontAtlasData{};

		TSet<uint8> TouchedAtlasPages;
		int32 ValidCount = 0;
		// Per-codepoint raw atlas index from Slate (before the uint8 truncation in Entry.TextureIndex).
		// Used by the raw -> combined translation below; lets the lookup stay correct even if Slate's FShapedGlyphFontAtlasData::TextureIndex ever widens past 255.
		TArray<int32> RawTextureIndices;
		RawTextureIndices.Init(INDEX_NONE, GlyphTableSize);

		// Walk ASCII Latin-1 visible range (0x20..0x7E plus DEL excluded).
		// One-character shaping: not ideal for ligatures but fine for fixed-width labels.
		// Bitmap rasterization is synchronous - FSlateFontCache::GetShapedGlyphFontAtlasData calls
		// AddNewEntry inline if the glyph isn't cached yet, which calls AddCharacter on the atlas
		// (immediately raster-blits the FreeType bitmap into the CPU-side atlas data + sets bNeedsUpdate).
		// No async worker queue, no poll required.
		for (int32 Codepoint = 0x20; Codepoint <= 0x7E; ++Codepoint)
		{
			const TCHAR Char = static_cast<TCHAR>(Codepoint);
			const FString CharString(1, &Char);
			const FShapedGlyphSequenceRef Sequence = FontCache->ShapeUnidirectionalText(
				CharString,
				FontInfo,
				/* FontScale  */ 1.0f,
				TextBiDi::ETextDirection::LeftToRight,
				ETextShapingMethod::KerningOnly);

			const TArray<FShapedGlyphEntry>& Glyphs = Sequence->GetGlyphsToRender();
			if (Glyphs.Num() == 0 || !Glyphs[0].HasValidGlyph())
			{
				continue;
			}

			// Bitmap path: synchronous rasterize, no async worker. Returns FShapedGlyphFontAtlasData (not Sdf).
			const FShapedGlyphFontAtlasData BitmapData = FontCache->GetShapedGlyphFontAtlasData(Glyphs[0], OutlineSettings);
			if (!BitmapData.Valid)
			{
				continue;
			}

			// Manually populate the FSdfGlyphFontAtlasData fields from FShapedGlyphFontAtlasData so the rest of
			// the pipeline (GGlyphTable lookup, Text() cursor math) is unchanged.
			// FShapedGlyphFontAtlasData bearings + size are pixel values at the bake's font size; the existing
			// SizeScale (ScreenSizePx / GTextFontSize) at submission time still produces correctly-scaled output.
			FSdfGlyphFontAtlasData& Entry = GGlyphTable[Codepoint];
			Entry = FSdfGlyphFontAtlasData{};
			Entry.HorizontalOffset = BitmapData.HorizontalOffset;
			Entry.VerticalOffset = BitmapData.VerticalOffset;
			Entry.StartU = BitmapData.StartU;
			Entry.StartV = BitmapData.StartV;
			Entry.USize = BitmapData.USize;
			Entry.VSize = BitmapData.VSize;
			Entry.TextureIndex = BitmapData.TextureIndex;
			RawTextureIndices[Codepoint] = static_cast<int32>(BitmapData.TextureIndex);
			Entry.Metrics.BearingX = static_cast<float>(BitmapData.HorizontalOffset);
			Entry.Metrics.BearingY = static_cast<float>(BitmapData.VerticalOffset);
			Entry.Metrics.Width  = static_cast<float>(BitmapData.USize);
			Entry.Metrics.Height = static_cast<float>(BitmapData.VSize);
			Entry.EmOuterSpread = 0.0f;
			Entry.EmInnerSpread = 0.0f;
			// bSupportsSdf / bPendingRespawn are SDF-domain fields; leave them at the FSdfGlyphFontAtlasData{} default (false) above.
			Entry.Valid = true;
			GGlyphAdvanceX[Codepoint] = Glyphs[0].XAdvance;

			TouchedAtlasPages.Add(Entry.TextureIndex);
			++ValidCount;
		}

		// Translate each glyph's TextureIndex from Slate's raw AllFontTextures space to the combined virtual index
		// GetAtlasPageResource() expects. Skipping this would silently bind the wrong page (every sample reads zero).
		{
			const int32 NumCombinedPages = FontCache->GetNumAtlasPages();
			TMap<int32, int32> RawToCombined;
			RawToCombined.Reserve(NumCombinedPages);
			for (int32 Combined = 0; Combined < NumCombinedPages; ++Combined)
			{
				const int32 Raw = FontCache->ConvertCombinedAtlasIndexToAllFontTexturesIndex(Combined);
				RawToCombined.Add(Raw, Combined);
			}

			// FSdfGlyphFontAtlasData::TextureIndex / FGpuTextGlyph::AtlasPage are both uint8; > 255 combined pages
			// would silently truncate. Disable affected glyphs and log instead of binding the wrong page.
			constexpr int32 MaxRepresentablePage = TNumericLimits<uint8>::Max();
			TSet<uint8> TouchedCombined;
			int32 RetranslatedCount = 0;
			int32 PageOverflowDropped = 0;
			for (int32 Codepoint = 0; Codepoint < GlyphTableSize; ++Codepoint)
			{
				FSdfGlyphFontAtlasData& Entry = GGlyphTable[Codepoint];
				if (!Entry.Valid)
				{
					continue;
				}
				// Use the un-truncated raw index captured during the first loop; Entry.TextureIndex is uint8 and would mis-lookup if Slate ever returns a raw index above 255.
				const int32 RawIndex = RawTextureIndices[Codepoint];
				const int32* CombinedPtr = RawIndex != INDEX_NONE ? RawToCombined.Find(RawIndex) : nullptr;
				if (CombinedPtr == nullptr)
				{
					Entry.Valid = false; // raw index absent from any atlas list; defensive.
					continue;
				}
				if (*CombinedPtr > MaxRepresentablePage)
				{
					Entry.Valid = false;
					++PageOverflowDropped;
					continue;
				}
				Entry.TextureIndex = static_cast<uint8>(*CombinedPtr);
				TouchedCombined.Add(Entry.TextureIndex);
				++RetranslatedCount;
			}
			TouchedAtlasPages = MoveTemp(TouchedCombined);
			if (PageOverflowDropped > 0)
			{
				UE_LOGF(LogDebugDraw, Warning, "%hs: %d glyphs dropped because their combined atlas page index exceeds uint8 (Slate reports %d combined pages).",
					__FUNCTION__, PageOverflowDropped, NumCombinedPages);
			}
			UE_LOGF(LogDebugDraw, Log, "%hs: translated %d glyphs from raw to combined atlas index (%d unique pages).",
				__FUNCTION__, RetranslatedCount, TouchedAtlasPages.Num());
		}

		// UpdateCache enqueues pending uploads; FlushRenderingCommands drains them so the snapshot below
		// captures populated textures, not empty ones.
		FontCache->UpdateCache();
		FlushRenderingCommands();

		// Pin every touched page via FTextureRHIRef. Holding the underlying FRHITexture alive defeats Slate's
		// FSlateShaderResource eviction (which dangles raw wrapper pointers in cooked builds).
		const int32 MaxTouchedPage = TouchedAtlasPages.Num() > 0 ? *Algo::MaxElement(TouchedAtlasPages) : -1;
		GPinnedAtlasPages.SetNum(MaxTouchedPage + 1);
		for (const uint8 PageIdx : TouchedAtlasPages)
		{
			GPinnedAtlasPages[PageIdx] = ResolveAtlasPageTexture(FontCache->GetAtlasPageResource(PageIdx));
		}

		// '?' is the substitute glyph returned for out-of-range / unmapped codepoints. If even it failed to bake,
		// the table is functionally unusable - report failure instead of silently emitting nothing.
		GPlaceholderGlyph = GGlyphTable[TEXT('?')];
		if (!GPlaceholderGlyph.Valid)
		{
			UE_LOGF(LogDebugDraw, Warning, "%hs: placeholder '?' glyph failed to bake; Text() will no-op.", __FUNCTION__);
			return false;
		}

		GGlyphTableBaked.store(true, std::memory_order_release);

		UE_LOGF(LogDebugDraw, Log, "%hs: baked %d glyphs across %d atlas pages.",
			__FUNCTION__, ValidCount, TouchedAtlasPages.Num());
		return ValidCount > 0;
	}

	// BakeGlyphTable_GT checks IsInGameThread() and mutates GGlyphTable in place.
	// FAutoConsoleCommand can be invoked from a remote-console thread (or any non-GT context that wires console input);
	// redirect to the game thread before running the bake so the GT assert never fires from a remote command.
	//
	// CAVEAT: the bake mutates GGlyphTable in place while ReBake is running.
	// Concurrent Text() submissions from worker threads that already passed IsGlyphTableBaked() can race against the mutation.
	// ReBake is a dev-only command intended for iteration on font / size; we accept potential transient glyph artifacts during the re-bake.
	static FAutoConsoleCommand GCmdReBakeGlyphTable(
		TEXT("UE.DebugDraw.Text.ReBakeGlyphTable"),
		TEXT("Re-runs the DebugDraw text glyph bake at the current UE.DebugDraw.Text.FontSize. Dev-only.\n")
		TEXT("Stop emitting UE::DebugDraw::Text() submissions before invoking - the bake mutates the glyph table in place and concurrent worker submissions can read torn entries during the rebake."),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			if (IsInGameThread())
			{
				BakeGlyphTable_GT();
			}
			else
			{
				AsyncTask(ENamedThreads::GameThread, []()
					{
						BakeGlyphTable_GT();
					});
			}
		}));

	//------------------------------------------------------------------------------------------
	// Color pack helper

	// Pass FColor bytes through unchanged - the target buffer is post-tonemap sRGB display space, so the shader emits byte/255.0 as the sRGB fraction the framebuffer expects.
	// An sRGB->linear conversion here would double-encode the gamma and darken the result.
	FORCEINLINE uint32 PackColorR8G8B8A8(const FColor& InColor)
	{
		return (static_cast<uint32>(InColor.A) << 24) | (static_cast<uint32>(InColor.B) << 16) | (static_cast<uint32>(InColor.G) << 8) | static_cast<uint32>(InColor.R);
	}

	//------------------------------------------------------------------------------------------
	// Submission resolve + batched slot reservation
	//
	// Shape decompositions resolve the pool/color once at entry and reserve N slots in a single fetch_add,
	// then write the slots without going through the per-primitive Line()/Triangle() path.
	// This eliminates N-1 atomic ops per shape and N-1 redundant CVar loads (overrides / routing / color pack).

	struct FLineRouting
	{
		FLinePool* Pool;
		uint32     PackedColor;
	};

	struct FTriangleSubmission
	{
		FTrianglePool* Pool;
		uint32         PackedColor;
	};

	FORCEINLINE FLineRouting ResolveLineRouting(const FColor& InColor, const EDepthTest InDepth)
	{
		EDepthTest EffDepth = InDepth;
		FColor EffColor = InColor;
		ApplySubmissionOverrides(EffDepth, EffColor);
		return { &GetLinePool(RouteTier(EffDepth, EffColor)), PackColorR8G8B8A8(EffColor) };
	}

	FORCEINLINE FTriangleSubmission ResolveTriangleSubmission(const FColor& InColor, const EDepthTest InDepth)
	{
		EDepthTest EffDepth = InDepth;
		FColor EffColor = InColor;
		ApplySubmissionOverrides(EffDepth, EffColor);
		return { &GetTrianglePool(RouteTier(EffDepth, EffColor)), PackColorR8G8B8A8(EffColor) };
	}

	// Reserve Count slots in Pool.
	// Returns the base slot index, or INDEX_NONE if any of the Count slots would land beyond Storage capacity
	// (in which case bOverflowed is set and the caller drops the entire batch).
	// All-or-nothing makes shape geometry consistent: a partially-filled box would otherwise show as a few stray edges with the rest missing.
	//
	// Memory ordering: relaxed fetch_add is sufficient because the slot store and the snapshot read are synchronized by the engine task-graph drain at OnEndFrame,
	// not by atomic happens-before on WriteCursor itself.
	// See the threading contract on UE::DebugDraw::Line in DebugDraw.h.
	//
	// AutoRTFM: shape submission may fire inside an open transaction; the fetch_add is wrapped in AutoRTFM::Open so the reservation is not rolled back on abort.
	// Intentional: a discarded transaction leaves the slot claimed but unwritten (stale/zero-init data).
	// Next OnEndFrame's snapshot treats it like any other lost batch - acceptable for debug-only visualization.
	FORCEINLINE int32 ReserveLineSlots(FLinePool& Pool, const int32 Count)
	{
		return AutoRTFM::Open([&]() -> int32
		{
			const int32 BaseSlot = Pool.WriteCursor.fetch_add(Count, std::memory_order_relaxed);
			// WriteCursor is intentionally not rolled back on overflow so OnEndFrame can read demand for auto-grow;
			// it can run away into int32 territory across many failed reservations. int64 promotion keeps the check correct.
			const int64 EndSlot = static_cast<int64>(BaseSlot) + static_cast<int64>(Count);
			if (BaseSlot < 0 || EndSlot > Pool.Storage.Num())
			{
				Pool.bOverflowed.store(1, std::memory_order_relaxed);
				return INDEX_NONE;
			}
			return BaseSlot;
		});
	}

	FORCEINLINE int32 ReserveTriangleSlots(FTrianglePool& Pool, const int32 Count)
	{
		return AutoRTFM::Open([&]() -> int32
		{
			const int32 BaseSlot = Pool.WriteCursor.fetch_add(Count, std::memory_order_relaxed);
			const int64 EndSlot = static_cast<int64>(BaseSlot) + static_cast<int64>(Count);
			if (BaseSlot < 0 || EndSlot > Pool.Storage.Num())
			{
				Pool.bOverflowed.store(1, std::memory_order_relaxed);
				return INDEX_NONE;
			}
			return BaseSlot;
		});
	}

	FORCEINLINE void WriteLineSlot(FLinePool& Pool, const int32 Slot, const FVector& Start, const FVector& End, const float Thickness, const uint32 PackedColor)
	{
		Pool.Storage[Slot] = FGpuLine{
			FVector3f(Start),
			Thickness,
			FVector3f(End),
			PackedColor
		};
	}

	FORCEINLINE void WriteTriangleSlot(FTrianglePool& Pool, const int32 Slot, const FVector& V0, const FVector& V1, const FVector& V2, const uint32 PackedColor)
	{
		Pool.Storage[Slot] = FGpuTriangle{
			FVector3f(V0),
			PackedColor,
			FVector3f(V1),
			0u,
			FVector3f(V2),
			0u
		};
	}
}

//------------------------------------------------------------------------------------------
// Public API

namespace UE::DebugDraw
{
#if UE_DEBUG_RENDERING_ENABLED

	void Line(const FVector& Start, const FVector& End, const FColor& Color, const float Thickness, const EDepthTest Depth)
	{
		using namespace UE::DebugDraw::Private;

		if (!IsEnabled())
		{
			return;
		}

		const FLineRouting Sub = ResolveLineRouting(Color, Depth);
		const int32 Slot = ReserveLineSlots(*Sub.Pool, 1);
		if (Slot != INDEX_NONE)
		{
			WriteLineSlot(*Sub.Pool, Slot, Start, End, Thickness, Sub.PackedColor);
		}
	}

	void Lines(TArrayView<const FLineSubmission> InLines)
	{
		using namespace UE::DebugDraw::Private;

		if (!IsEnabled() || InLines.IsEmpty())
		{
			return;
		}

		// Resolve each input line to its destination pool + packed color up front.
		// Per-line routing because the alpha tier (opaque vs translucent) and Depth mode (WD vs AOT) can vary across the batch.
		struct FResolvedSlot { FLinePool* Pool; uint32 PackedColor; };
		TArray<FResolvedSlot, TInlineAllocator<32>> Resolved;
		for (const FLineSubmission& InLine : InLines)
		{
			const FLineRouting Routing = ResolveLineRouting(InLine.Color, InLine.Depth);
			Resolved.Add({ Routing.Pool, Routing.PackedColor });
		}

		// Bucket by destination pool so we issue one fetch_add per pool instead of one per line.
		// Pool pointers are stable (static FLinePool objects). The current tier topology produces at most 4 unique line pools (WD-Opaque, WD-Translucent, AOT-Opaque, AOT-Translucent); a small linear scan beats a TMap.
		constexpr int32 MaxBuckets = 4;
		FLinePool* BucketPools[MaxBuckets] = {};
		int32 BucketCounts[MaxBuckets] = {};
		int32 NumBuckets = 0;
		auto FindBucket = [&](FLinePool* Pool) -> int32
		{
			for (int32 i = 0; i < NumBuckets; ++i)
			{
				if (BucketPools[i] == Pool)
				{
					return i;
				}
			}
			return INDEX_NONE;
		};

		for (const FResolvedSlot& Res : Resolved)
		{
			int32 BucketIdx = FindBucket(Res.Pool);
			if (BucketIdx == INDEX_NONE)
			{
				// Invariant: the tier topology produces at most MaxBuckets distinct line pools (WD-Opaque / WD-Translucent / AOT-Opaque / AOT-Translucent).
				// Hitting this ensure means RouteTier or the pool table grew a new tier without updating MaxBuckets.
				if (!ensureMsgf(NumBuckets < MaxBuckets, TEXT("UE::DebugDraw::Lines: tier topology produced more than %d unique line pools; bucketing cannot fit. Drop excess lines instead of corrupting the batch."), MaxBuckets))
				{
					return;
				}
				BucketIdx = NumBuckets++;
				BucketPools[BucketIdx] = Res.Pool;
				BucketCounts[BucketIdx] = 0;
			}
			++BucketCounts[BucketIdx];
		}

		// One atomic slot reservation per pool covering all that pool's lines.
		int32 BucketBaseSlots[MaxBuckets] = {};
		for (int32 i = 0; i < NumBuckets; ++i)
		{
			// Lift BucketPools[i] into a local so static analyzer can track non-nullness: the bucketing loop above only ever assigns a non-null Res.Pool.
			FLinePool* const Pool = BucketPools[i];
			check(Pool != nullptr);
			BucketBaseSlots[i] = ReserveLineSlots(*Pool, BucketCounts[i]);
		}

		// Write each line at its per-pool offset. INDEX_NONE base means the pool overflowed; drop the whole bucket so partial shapes are not left half-filled.
		int32 BucketCursors[MaxBuckets] = {};
		for (int32 i = 0; i < InLines.Num(); ++i)
		{
			const FResolvedSlot& Res = Resolved[i];
			const int32 BucketIdx = FindBucket(Res.Pool);
			if (BucketBaseSlots[BucketIdx] == INDEX_NONE)
			{
				continue;
			}
			const FLineSubmission& InLine = InLines[i];
			const int32 Slot = BucketBaseSlots[BucketIdx] + BucketCursors[BucketIdx]++;
			WriteLineSlot(*Res.Pool, Slot, InLine.Start, InLine.End, InLine.Thickness, Res.PackedColor);
		}
	}

	void Box(const FVector& Center, const FVector& Extent, const FQuat& Rotation, const FColor& Color, const float Thickness, const EDepthTest Depth)
	{
		using namespace UE::DebugDraw::Private;

		if (!IsEnabled())
		{
			return;
		}

		// 8 corners in local space.
		const FVector LocalCorners[8] = {
			FVector(-Extent.X, -Extent.Y, -Extent.Z),
			FVector(Extent.X, -Extent.Y, -Extent.Z),
			FVector(Extent.X, Extent.Y, -Extent.Z),
			FVector(-Extent.X, Extent.Y, -Extent.Z),
			FVector(-Extent.X, -Extent.Y, Extent.Z),
			FVector(Extent.X, -Extent.Y, Extent.Z),
			FVector(Extent.X, Extent.Y, Extent.Z),
			FVector(-Extent.X, Extent.Y, Extent.Z),
		};

		// Build a single rotation+translation matrix and TransformPosition each local corner.
		// Cheaper than 8x FQuat::RotateVector (each ~15 mul + 12 add) and SIMD-friendly for the compiler to auto-vectorize the 8-iteration loop.
		const FMatrix LocalToWorld = FQuatRotationTranslationMatrix(Rotation, Center);
		FVector WorldCorners[8];
		for (int32 i = 0; i < 8; ++i)
		{
			WorldCorners[i] = LocalToWorld.TransformPosition(LocalCorners[i]);
		}

		// 12 edges: 4 bottom, 4 top, 4 verticals.
		static constexpr int32 Edges[BoxEdgeCount][2] = {
			{0, 1}, {1, 2}, {2, 3}, {3, 0},
			{4, 5}, {5, 6}, {6, 7}, {7, 4},
			{0, 4}, {1, 5}, {2, 6}, {3, 7},
		};
		static_assert(UE_ARRAY_COUNT(Edges) == BoxEdgeCount, "Box edge table size must match BoxEdgeCount.");

		// Resolve overrides + routing once for the whole shape, then a single batched reservation.
		const FLineRouting Sub = ResolveLineRouting(Color, Depth);
		const int32 BaseSlot = ReserveLineSlots(*Sub.Pool, BoxEdgeCount);
		if (BaseSlot == INDEX_NONE)
		{
			return;
		}
		for (int32 i = 0; i < BoxEdgeCount; ++i)
		{
			WriteLineSlot(*Sub.Pool, BaseSlot + i, WorldCorners[Edges[i][0]], WorldCorners[Edges[i][1]], Thickness, Sub.PackedColor);
		}
	}

	// Note: Circle, SolidCircle, and SolidSphere/SolidCylinder/SolidCapsule/SolidCone scale their segment counts via ScaleSegments() at the entry of their bodies.
	// The wireframe Sphere / Cylinder / Cone / Capsule already do the same.
	// Box is unaffected (12 fixed edges).
	void Sphere(const FVector& Center, const float Radius, const int32 Segments, const FColor& Color, const float Thickness, const EDepthTest Depth)
	{
		using namespace UE::DebugDraw::Private;

		if (!IsEnabled())
		{
			return;
		}

		// UV-grid wireframe: NumSegments parallels x NumSegments meridians, 2 lines per cell.
		// NumSegments is capped at GSphereMaxSides (UE.DebugDraw.SphereMaxSides) so the per-sphere line count stays bounded when callers pass large Segments.
		// The cap is applied AFTER ScaleSegments so the multiplier and the cap compose as expected (multiplier first, then ceiling).
		// Cap is itself clamped to >= MinCircleSides at use so a misconfigured value cannot produce degenerate geometry.
		const int32 SphereMaxSides = FMath::Max(GSphereMaxSides, MinCircleSides);
		const int32 NumSegments = FMath::Min(ScaleSegments(Segments, MinCircleSides), SphereMaxSides);

		const FLineRouting Sub = ResolveLineRouting(Color, Depth);
		const int32 NumLines = NumSegments * NumSegments * 2;
		const int32 BaseSlot = ReserveLineSlots(*Sub.Pool, NumLines);
		if (BaseSlot == INDEX_NONE)
		{
			return;
		}

		// PhiRing covers the full longitude circle (2pi / NumSegments step).
		// ThetaRing covers latitudes [0, pi] - encoded by treating (2 * NumSegments) as the segment count so theta_i = (2*pi / (2 * NumSegments)) * i = pi * i / NumSegments.
		// Mirrors the SolidSphere parameterization above.
		// Without the half-sweep latitude (i.e., reusing the same 2pi Ring table for both axes) the loop traces the sphere TWICE.
		// Bands at LatIdx=k and LatIdx=N-k share the same Z altitude but opposite XY orientation, producing two parallels per altitude.
		const TConstArrayView<FVector2f> PhiRing = GetUnitCircleTable(NumSegments);
		const TConstArrayView<FVector2f> ThetaRing = GetUnitCircleTable(2 * NumSegments);

		int32 Slot = BaseSlot;
		for (int32 LatIdx = 0; LatIdx < NumSegments; ++LatIdx)
		{
			const float CosY1 = ThetaRing[LatIdx].X;
			const float SinY1 = ThetaRing[LatIdx].Y;
			const float CosY2 = ThetaRing[LatIdx + 1].X;
			const float SinY2 = ThetaRing[LatIdx + 1].Y;

			// V1 / V3 start at longitude 0 (PhiRing[0] = (1, 0)), on the +X meridian of their respective latitude bands.
			FVector V1(Center.X + Radius * SinY1, Center.Y, Center.Z + Radius * CosY1);
			FVector V3(Center.X + Radius * SinY2, Center.Y, Center.Z + Radius * CosY2);

			for (int32 LonIdx = 1; LonIdx <= NumSegments; ++LonIdx)
			{
				const float CosX = PhiRing[LonIdx].X;
				const float SinX = PhiRing[LonIdx].Y;
				const FVector V2(Center.X + Radius * (CosX * SinY1), Center.Y + Radius * (SinX * SinY1), Center.Z + Radius * CosY1);
				const FVector V4(Center.X + Radius * (CosX * SinY2), Center.Y + Radius * (SinX * SinY2), Center.Z + Radius * CosY2);

				// Parallel (V1 -> V2, same latitude) and meridian (V1 -> V3, same longitude). 2 lines per (LatIdx, LonIdx) cell.
				WriteLineSlot(*Sub.Pool, Slot++, V1, V2, Thickness, Sub.PackedColor);
				WriteLineSlot(*Sub.Pool, Slot++, V1, V3, Thickness, Sub.PackedColor);

				V1 = V2;
				V3 = V4;
			}
		}
	}

	namespace Private
	{
		// Helpers used by Capsule and Circle.
		// Each writes its lines into a pre-reserved slot range in Sub.Pool, advancing OutSlot in place.
		// Caller is responsible for reserving at least the matching number of slots (NumSides for AddCircle, NumSides/2 for AddHalfCircle)
		// and for ensuring Sub.PackedColor + Thickness are correct.
		FORCEINLINE void AddCircleBatched(const FLineRouting& Sub,
			int32& InOutSlot,
			const FVector& Base,
			const FVector& X,
			const FVector& Y,
			const float Radius,
			int32 NumSides,
			const float Thickness)
		{
			using namespace UE::DebugDraw::Private;
			NumSides = FMath::Max(NumSides, MinHalfCircleSides);
			const TConstArrayView<FVector2f> Ring = GetUnitCircleTable(NumSides);
			const FVector XScaled = X * Radius;
			const FVector YScaled = Y * Radius;
			FVector LastVertex = Base + XScaled;
			for (int32 i = 0; i < NumSides; ++i)
			{
				const FVector Vertex = Base + XScaled * Ring[i + 1].X + YScaled * Ring[i + 1].Y;
				WriteLineSlot(*Sub.Pool, InOutSlot++, LastVertex, Vertex, Thickness, Sub.PackedColor);
				LastVertex = Vertex;
			}
		}

		FORCEINLINE void AddHalfCircleBatched(const FLineRouting& Sub,
			int32& InOutSlot,
			const FVector& Base,
			const FVector& X,
			const FVector& Y,
			const float Radius,
			int32 NumSides,
			const float Thickness)
		{
			using namespace UE::DebugDraw::Private;
			NumSides = FMath::Max(NumSides, MinHalfCircleSides);
			const TConstArrayView<FVector2f> Ring = GetUnitCircleTable(NumSides);
			const FVector XScaled = X * Radius;
			const FVector YScaled = Y * Radius;
			FVector LastVertex = Base + XScaled;
			const int32 HalfSides = NumSides / 2;
			for (int32 i = 0; i < HalfSides; ++i)
			{
				const FVector Vertex = Base + XScaled * Ring[i + 1].X + YScaled * Ring[i + 1].Y;
				WriteLineSlot(*Sub.Pool, InOutSlot++, LastVertex, Vertex, Thickness, Sub.PackedColor);
				LastVertex = Vertex;
			}
		}
	}

	void Arrow(const FVector& Start, const FVector& End, const float ArrowSize, const FColor& Color, const float Thickness, const EDepthTest Depth)
	{
		using namespace UE::DebugDraw::Private;
		if (!IsEnabled())
		{
			return;
		}

		FVector Dir = (End - Start);
		// Skip degenerate input: Start==End leaves Dir zero, which would feed a zero-column basis to FindBestAxisVectors and produce a head with NaN/garbage extents.
		if (!Dir.Normalize())
		{
			return;
		}
		FVector Up(0, 0, 1);
		FVector Right = Dir ^ Up;
		if (!Right.IsNormalized())
		{
			Dir.FindBestAxisVectors(Up, Right);
		}
		const FVector Origin = FVector::ZeroVector;
		FMatrix TM;
		TM.SetAxes(&Dir, &Right, &Up, &Origin);

		// Head extents = sqrt(ArrowSize). Producers pass area-like values and expect a length-like head.
		const float ArrowSqrt = FMath::Sqrt(ArrowSize);
		const FVector HeadA = End + TM.TransformPosition(FVector(-ArrowSqrt, ArrowSqrt, 0));
		const FVector HeadB = End + TM.TransformPosition(FVector(-ArrowSqrt, -ArrowSqrt, 0));

		const FLineRouting Sub = ResolveLineRouting(Color, Depth);
		const int32 BaseSlot = ReserveLineSlots(*Sub.Pool, 3);
		if (BaseSlot == INDEX_NONE)
		{
			return;
		}
		WriteLineSlot(*Sub.Pool, BaseSlot + 0, Start, End, Thickness, Sub.PackedColor);
		WriteLineSlot(*Sub.Pool, BaseSlot + 1, End, HeadA, Thickness, Sub.PackedColor);
		WriteLineSlot(*Sub.Pool, BaseSlot + 2, End, HeadB, Thickness, Sub.PackedColor);
	}

	void CoordinateSystem(const FVector& Location, const FRotator& Rotation, const float Scale, const float Thickness, const EDepthTest Depth)
	{
		using namespace UE::DebugDraw::Private;
		if (!IsEnabled())
		{
			return;
		}

		const FRotationMatrix R(Rotation);
		const FVector X = R.GetScaledAxis(EAxis::X);
		const FVector Y = R.GetScaledAxis(EAxis::Y);
		const FVector Z = R.GetScaledAxis(EAxis::Z);

		// Each axis is its own color so we can't share a single submission.
		// Three scalar resolves + three single-slot reservations is still 3x cheaper than calling Line() since each Line() also re-resolves.
		Line(Location, Location + X * Scale, FColor::Red, Thickness, Depth);
		Line(Location, Location + Y * Scale, FColor::Green, Thickness, Depth);
		Line(Location, Location + Z * Scale, FColor::Blue, Thickness, Depth);
	}

	void Crosshairs(const FVector& Location, const FRotator& Rotation, const float Scale, const FColor& Color, const EDepthTest Depth)
	{
		using namespace UE::DebugDraw::Private;
		if (!IsEnabled())
		{
			return;
		}

		const FRotationMatrix R(Rotation);
		const FVector X = 0.5f * R.GetScaledAxis(EAxis::X);
		const FVector Y = 0.5f * R.GetScaledAxis(EAxis::Y);
		const FVector Z = 0.5f * R.GetScaledAxis(EAxis::Z);

		const FLineRouting Sub = ResolveLineRouting(Color, Depth);
		const int32 BaseSlot = ReserveLineSlots(*Sub.Pool, PointAxisCount);
		if (BaseSlot == INDEX_NONE)
		{
			return;
		}
		WriteLineSlot(*Sub.Pool, BaseSlot + 0, Location - X * Scale, Location + X * Scale, HairlineThickness, Sub.PackedColor);
		WriteLineSlot(*Sub.Pool, BaseSlot + 1, Location - Y * Scale, Location + Y * Scale, HairlineThickness, Sub.PackedColor);
		WriteLineSlot(*Sub.Pool, BaseSlot + 2, Location - Z * Scale, Location + Z * Scale, HairlineThickness, Sub.PackedColor);
	}

	void Capsule(const FVector& Center, const float HalfHeight, const float Radius, const FQuat& Rotation, const FColor& Color, const float Thickness, const EDepthTest Depth)
	{
		using namespace UE::DebugDraw::Private;
		if (!IsEnabled())
		{
			return;
		}

		const int32 DrawCollisionSides = ScaleSegments(DefaultCapsuleSides, MinCircleSides);
		const FMatrix Axes = FQuatRotationTranslationMatrix(Rotation, FVector::ZeroVector);
		const FVector XAxis = Axes.GetScaledAxis(EAxis::X);
		const FVector YAxis = Axes.GetScaledAxis(EAxis::Y);
		const FVector ZAxis = Axes.GetScaledAxis(EAxis::Z);

		const float HalfAxis = FMath::Max<float>(HalfHeight - Radius, 1.f);
		const FVector TopEnd = Center + HalfAxis * ZAxis;
		const FVector BottomEnd = Center - HalfAxis * ZAxis;

		// Single batched reservation for all sub-shapes:
		//   2 full circles (top, bottom)            : 2 * Sides
		//   4 half circles (top YZ, top XZ, bot YZ, bot XZ): 4 * (Sides / 2)
		//   4 vertical lines (cyl wall)             : 4
		const int32 Sides = FMath::Max(DrawCollisionSides, MinHalfCircleSides);
		const int32 NumLines = (Sides * 2) + ((Sides / 2) * 4) + 4;

		FLineRouting Sub = ResolveLineRouting(Color, Depth);
		const int32 BaseSlot = ReserveLineSlots(*Sub.Pool, NumLines);
		if (BaseSlot == INDEX_NONE)
		{
			return;
		}
		int32 Slot = BaseSlot;

		AddCircleBatched(Sub, Slot, TopEnd,    XAxis, YAxis, Radius, Sides, Thickness);
		AddCircleBatched(Sub, Slot, BottomEnd, XAxis, YAxis, Radius, Sides, Thickness);

		AddHalfCircleBatched(Sub, Slot, TopEnd, YAxis, ZAxis, Radius, Sides, Thickness);
		AddHalfCircleBatched(Sub, Slot, TopEnd, XAxis, ZAxis, Radius, Sides, Thickness);

		const FVector NegZAxis = -ZAxis;
		AddHalfCircleBatched(Sub, Slot, BottomEnd, YAxis, NegZAxis, Radius, Sides, Thickness);
		AddHalfCircleBatched(Sub, Slot, BottomEnd, XAxis, NegZAxis, Radius, Sides, Thickness);

		WriteLineSlot(*Sub.Pool, Slot++, TopEnd + Radius * XAxis, BottomEnd + Radius * XAxis, Thickness, Sub.PackedColor);
		WriteLineSlot(*Sub.Pool, Slot++, TopEnd - Radius * XAxis, BottomEnd - Radius * XAxis, Thickness, Sub.PackedColor);
		WriteLineSlot(*Sub.Pool, Slot++, TopEnd + Radius * YAxis, BottomEnd + Radius * YAxis, Thickness, Sub.PackedColor);
		WriteLineSlot(*Sub.Pool, Slot++, TopEnd - Radius * YAxis, BottomEnd - Radius * YAxis, Thickness, Sub.PackedColor);
	}

	void Cone(const FVector& Origin,
		const FVector& Direction,
		const float Length,
		const float AngleWidth,
		const float AngleHeight,
		int32 NumSides,
		const FColor& Color,
		const float Thickness,
		const EDepthTest Depth)
	{
		using namespace UE::DebugDraw::Private;
		if (!IsEnabled())
		{
			return;
		}

		NumSides = ScaleSegments(NumSides, MinCircleSides);
		const float Angle1 = FMath::Clamp<float>(AngleHeight, UE_KINDA_SMALL_NUMBER, (UE_PI - UE_KINDA_SMALL_NUMBER));
		const float Angle2 = FMath::Clamp<float>(AngleWidth, UE_KINDA_SMALL_NUMBER, (UE_PI - UE_KINDA_SMALL_NUMBER));
		const float SinX_2 = FMath::Sin(0.5f * Angle1);
		const float SinY_2 = FMath::Sin(0.5f * Angle2);
		const float SinSqX_2 = SinX_2 * SinX_2;
		const float SinSqY_2 = SinY_2 * SinY_2;

		TArray<FVector, TInlineAllocator<64>> ConeVerts;
		ConeVerts.AddUninitialized(NumSides);

		// Thi = (2*PI / NumSides) * i; cache lookup replaces FMath::Sin(Thi) / FMath::Cos(Thi).
		const TConstArrayView<FVector2f> ThiRing = GetUnitCircleTable(NumSides);
		for (int32 i = 0; i < NumSides; ++i)
		{
			const float Phi = FMath::Atan2(ThiRing[i].Y * SinY_2, ThiRing[i].X * SinX_2);
			float SinPhi, CosPhi;
			FMath::SinCos(&SinPhi, &CosPhi, Phi);
			const float SinSqPhi = SinPhi * SinPhi;
			const float CosSqPhi = CosPhi * CosPhi;

			const float RSq = SinSqX_2 * SinSqY_2 / (SinSqX_2 * SinSqPhi + SinSqY_2 * CosSqPhi);
			const float R = FMath::Sqrt(RSq);
			const float Sqr = FMath::Sqrt(1 - RSq);
			const float Alpha = R * CosPhi;
			const float Beta = R * SinPhi;

			ConeVerts[i].X = (1 - 2 * RSq);
			ConeVerts[i].Y = 2 * Sqr * Alpha;
			ConeVerts[i].Z = 2 * Sqr * Beta;
		}

		FVector YAxis, ZAxis;
		const FVector DirectionNorm = Direction.GetSafeNormal();
		DirectionNorm.FindBestAxisVectors(YAxis, ZAxis);
		const FMatrix ConeToWorld = FScaleMatrix(FVector(Length)) * FMatrix(DirectionNorm, YAxis, ZAxis, Origin);
		const FVector Apex = ConeToWorld.GetOrigin();

		// 2*N apex-to-rim + rim segments.
		// Single batched reservation.
		const int32 NumLines = NumSides * 2;
		const FLineRouting Sub = ResolveLineRouting(Color, Depth);
		const int32 BaseSlot = ReserveLineSlots(*Sub.Pool, NumLines);
		if (BaseSlot == INDEX_NONE)
		{
			return;
		}

		FVector CurrentPoint = FVector::ZeroVector;
		FVector PrevPoint = FVector::ZeroVector;
		FVector FirstPoint = FVector::ZeroVector;
		int32 Slot = BaseSlot;
		for (int32 i = 0; i < NumSides; ++i)
		{
			CurrentPoint = ConeToWorld.TransformPosition(ConeVerts[i]);
			WriteLineSlot(*Sub.Pool, Slot++, Apex, CurrentPoint, Thickness, Sub.PackedColor);

			if (i > 0)
			{
				WriteLineSlot(*Sub.Pool, Slot++, PrevPoint, CurrentPoint, Thickness, Sub.PackedColor);
			}
			else
			{
				FirstPoint = CurrentPoint;
			}
			PrevPoint = CurrentPoint;
		}
		WriteLineSlot(*Sub.Pool, Slot, CurrentPoint, FirstPoint, Thickness, Sub.PackedColor);
	}

	void Cylinder(const FVector& Start, const FVector& End, const float Radius, int32 Segments, const FColor& Color, const float Thickness, const EDepthTest Depth)
	{
		using namespace UE::DebugDraw::Private;
		if (!IsEnabled())
		{
			return;
		}

		Segments = ScaleSegments(Segments, MinCircleSides);

		FVector Axis = (End - Start).GetSafeNormal();
		if (Axis.IsZero())
		{
			Axis = FVector(0.f, 0.f, 1.f);
		}

		FVector Perp1, Perp2;
		Axis.FindBestAxisVectors(Perp1, Perp2);

		// 3 lines per segment: vertical, bottom arc, top arc.
		const int32 NumLines = Segments * 3;
		const FLineRouting Sub = ResolveLineRouting(Color, Depth);
		const int32 BaseSlot = ReserveLineSlots(*Sub.Pool, NumLines);
		if (BaseSlot == INDEX_NONE)
		{
			return;
		}

		// Cached unit-circle table replaces per-iteration FMath::SinCos in the hot ring loop.
		// Hoist Perp1 * Radius / Perp2 * Radius out of the loop so each segment is just two FVector muls + adds.
		const TConstArrayView<FVector2f> Ring = GetUnitCircleTable(Segments);
		const FVector Perp1Scaled = Perp1 * Radius;
		const FVector Perp2Scaled = Perp2 * Radius;
		FVector P1 = Start + Perp1Scaled;
		FVector P3 = End + Perp1Scaled;
		int32 Slot = BaseSlot;
		for (int32 i = 0; i < Segments; ++i)
		{
			const FVector R2 = Perp1Scaled * Ring[i + 1].X + Perp2Scaled * Ring[i + 1].Y;
			const FVector P2 = Start + R2;
			const FVector P4 = End + R2;

			WriteLineSlot(*Sub.Pool, Slot++, P2, P4, Thickness, Sub.PackedColor); // vertical
			WriteLineSlot(*Sub.Pool, Slot++, P1, P2, Thickness, Sub.PackedColor); // bottom arc
			WriteLineSlot(*Sub.Pool, Slot++, P3, P4, Thickness, Sub.PackedColor); // top arc

			P1 = P2;
			P3 = P4;
		}
	}

	void Circle(const FVector& Center, const FVector& UpAxis, const float Radius, const int32 NumSides, const FColor& Color, const float Thickness, const EDepthTest Depth)
	{
		using namespace UE::DebugDraw::Private;
		if (!IsEnabled())
		{
			return;
		}

		const int32 ScaledSides = ScaleSegments(NumSides, MinCircleSides);
		FVector AxisZ = UpAxis.GetSafeNormal();
		if (AxisZ.IsNearlyZero())
		{
			AxisZ = FVector::UpVector;
		}
		FVector AxisX, AxisY;
		AxisZ.FindBestAxisVectors(AxisX, AxisY);

		const int32 Sides = FMath::Max(ScaledSides, MinHalfCircleSides);
		FLineRouting Sub = ResolveLineRouting(Color, Depth);
		const int32 BaseSlot = ReserveLineSlots(*Sub.Pool, Sides);
		if (BaseSlot == INDEX_NONE)
		{
			return;
		}
		int32 Slot = BaseSlot;
		AddCircleBatched(Sub, Slot, Center, AxisX, AxisY, Radius, Sides, Thickness);
	}

	void Point(const FVector& Position, const float Size, const FColor& Color, const EDepthTest Depth)
	{
		using namespace UE::DebugDraw::Private;
		if (!IsEnabled())
		{
			return;
		}

		const float Half = Size * 0.5f;
		const FLineRouting Sub = ResolveLineRouting(Color, Depth);
		const int32 BaseSlot = ReserveLineSlots(*Sub.Pool, PointAxisCount);
		if (BaseSlot == INDEX_NONE)
		{
			return;
		}
		WriteLineSlot(*Sub.Pool, BaseSlot + 0, Position - FVector(Half, 0, 0), Position + FVector(Half, 0, 0), HairlineThickness, Sub.PackedColor);
		WriteLineSlot(*Sub.Pool, BaseSlot + 1, Position - FVector(0, Half, 0), Position + FVector(0, Half, 0), HairlineThickness, Sub.PackedColor);
		WriteLineSlot(*Sub.Pool, BaseSlot + 2, Position - FVector(0, 0, Half), Position + FVector(0, 0, Half), HairlineThickness, Sub.PackedColor);
	}

	void Triangle(const FVector& V0, const FVector& V1, const FVector& V2, const FColor& Color, const EDepthTest Depth)
	{
		using namespace UE::DebugDraw::Private;

		if (!IsEnabled())
		{
			return;
		}

		const FTriangleSubmission Sub = ResolveTriangleSubmission(Color, Depth);
		const int32 Slot = ReserveTriangleSlots(*Sub.Pool, 1);
		if (Slot != INDEX_NONE)
		{
			WriteTriangleSlot(*Sub.Pool, Slot, V0, V1, V2, Sub.PackedColor);
		}
	}

	void Mesh(const TArrayView<const FVector> Verts, const TArrayView<const int32> Indices, const FColor& Color, const EDepthTest Depth)
	{
		using namespace UE::DebugDraw::Private;
		if (!IsEnabled())
		{
			return;
		}

		const int32 NumTris = Indices.Num() / TriangleIndexStride;
		if (NumTris <= 0)
		{
			return;
		}

		const FTriangleSubmission Sub = ResolveTriangleSubmission(Color, Depth);
		const int32 BaseSlot = ReserveTriangleSlots(*Sub.Pool, NumTris);
		if (BaseSlot == INDEX_NONE)
		{
			return;
		}

		// Invalid triangles fill their slot with a degenerate (zero-area) triangle so the rasterizer drops them cheaply.
		// Avoids a pre-pass to count valid triangles.
		const int32 VertCount = Verts.Num();
		for (int32 t = 0; t < NumTris; ++t)
		{
			const int32 i = t * TriangleIndexStride;
			const int32 Ia = Indices[i];
			const int32 Ib = Indices[i + 1];
			const int32 Ic = Indices[i + 2];
			if (Ia < 0 || Ia >= VertCount || Ib < 0 || Ib >= VertCount || Ic < 0 || Ic >= VertCount)
			{
				WriteTriangleSlot(*Sub.Pool, BaseSlot + t, FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector, Sub.PackedColor);
				continue;
			}
			WriteTriangleSlot(*Sub.Pool, BaseSlot + t, Verts[Ia], Verts[Ib], Verts[Ic], Sub.PackedColor);
		}
	}

	void MeshDoubleSided(const TArrayView<const FVector> Verts, const TArrayView<const int32> Indices, const FColor& Color, const EDepthTest Depth)
	{
		using namespace UE::DebugDraw::Private;
		if (!IsEnabled())
		{
			return;
		}

		const int32 NumTris = Indices.Num() / TriangleIndexStride;
		if (NumTris <= 0)
		{
			return;
		}

		// Front face as submitted, then a second triangle with reversed winding so the surface is rasterized regardless of which side the camera views from.
		// WD-Translucent culls back faces (CM_CW); without the second emission, wrong-wound user triangles disappear from the unintended viewing side.
		const FTriangleSubmission Sub = ResolveTriangleSubmission(Color, Depth);
		const int32 BaseSlot = ReserveTriangleSlots(*Sub.Pool, NumTris * 2);
		if (BaseSlot == INDEX_NONE)
		{
			return;
		}

		const int32 VertCount = Verts.Num();
		for (int32 t = 0; t < NumTris; ++t)
		{
			const int32 i = t * TriangleIndexStride;
			const int32 Ia = Indices[i];
			const int32 Ib = Indices[i + 1];
			const int32 Ic = Indices[i + 2];
			const int32 SlotFront = BaseSlot + t * 2;
			const int32 SlotBack = SlotFront + 1;
			if (Ia < 0 || Ia >= VertCount || Ib < 0 || Ib >= VertCount || Ic < 0 || Ic >= VertCount)
			{
				WriteTriangleSlot(*Sub.Pool, SlotFront, FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector, Sub.PackedColor);
				WriteTriangleSlot(*Sub.Pool, SlotBack, FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector, Sub.PackedColor);
				continue;
			}
			WriteTriangleSlot(*Sub.Pool, SlotFront, Verts[Ia], Verts[Ib], Verts[Ic], Sub.PackedColor);
			WriteTriangleSlot(*Sub.Pool, SlotBack, Verts[Ia], Verts[Ic], Verts[Ib], Sub.PackedColor);
		}
	}

	void SolidBox(const FVector& Center, const FVector& Extent, const FQuat& Rotation, const FColor& Color, const EDepthTest Depth)
	{
		using namespace UE::DebugDraw::Private;
		if (!IsEnabled())
		{
			return;
		}

		// 8 corners in local space, then rotated + translated into world via a single matrix (cheaper than 8x FQuat::RotateVector and SIMD-friendly for the inner loop).
		const FVector LocalCorners[8] = {
			FVector(-Extent.X, -Extent.Y, -Extent.Z),
			FVector(Extent.X, -Extent.Y, -Extent.Z),
			FVector(Extent.X, Extent.Y, -Extent.Z),
			FVector(-Extent.X, Extent.Y, -Extent.Z),
			FVector(-Extent.X, -Extent.Y, Extent.Z),
			FVector(Extent.X, -Extent.Y, Extent.Z),
			FVector(Extent.X, Extent.Y, Extent.Z),
			FVector(-Extent.X, Extent.Y, Extent.Z),
		};
		const FMatrix LocalToWorld = FQuatRotationTranslationMatrix(Rotation, Center);
		FVector C[8];
		for (int32 i = 0; i < 8; ++i)
		{
			C[i] = LocalToWorld.TransformPosition(LocalCorners[i]);
		}

		// Two triangles per face, six faces, 12 triangles total.
		// Single-sided: under WD-Translucent CM_CW back-face culling, faces are visible only from outside the box.
		// Inside-camera is not a supported viewing case; the small visual win was not worth the 2x triangle cost.
		// Triangle vertex indices (a,b,c) per slot, in the order produced before:
		//   bottom:  (0,1,2) (0,2,3)  top: (4,6,5) (4,7,6)  front: (0,5,1) (0,4,5)
		//   back:    (2,7,3) (2,6,7)  right: (1,6,2) (1,5,6)  left:  (3,4,0) (3,7,4)
		static constexpr int32 TriIndices[BoxTriangleCount][3] = {
			{0, 1, 2}, {0, 2, 3},
			{4, 6, 5}, {4, 7, 6},
			{0, 5, 1}, {0, 4, 5},
			{2, 7, 3}, {2, 6, 7},
			{1, 6, 2}, {1, 5, 6},
			{3, 4, 0}, {3, 7, 4},
		};
		static_assert(UE_ARRAY_COUNT(TriIndices) == BoxTriangleCount, "SolidBox triangle table size must match BoxTriangleCount.");
		const FTriangleSubmission TriSub = ResolveTriangleSubmission(Color, Depth);
		const int32 TriBaseSlot = ReserveTriangleSlots(*TriSub.Pool, BoxTriangleCount);
		if (TriBaseSlot != INDEX_NONE)
		{
			for (int32 i = 0; i < BoxTriangleCount; ++i)
			{
				WriteTriangleSlot(*TriSub.Pool, TriBaseSlot + i, C[TriIndices[i][0]], C[TriIndices[i][1]], C[TriIndices[i][2]], TriSub.PackedColor);
			}
		}

		// Overlay the 12 edge lines so the outline stays readable even when the fill is faded.
		// Outline alpha is forced to 255 so the wireframe stays opaque regardless of the fill alpha.
		// Gated by UE.DebugDraw.SolidOutline.
		if (GSolidOutline != 0)
		{
			static constexpr int32 Edges[BoxEdgeCount][2] = {
				{0, 1}, {1, 2}, {2, 3}, {3, 0},
				{4, 5}, {5, 6}, {6, 7}, {7, 4},
				{0, 4}, {1, 5}, {2, 6}, {3, 7},
			};
			FColor OutlineColor = Color;
			OutlineColor.A = OpaqueAlpha;
			const FLineRouting LineSub = ResolveLineRouting(OutlineColor, Depth);
			const int32 LineBaseSlot = ReserveLineSlots(*LineSub.Pool, BoxEdgeCount);
			if (LineBaseSlot != INDEX_NONE)
			{
				for (int32 i = 0; i < BoxEdgeCount; ++i)
				{
					WriteLineSlot(*LineSub.Pool, LineBaseSlot + i, C[Edges[i][0]], C[Edges[i][1]], HairlineThickness, LineSub.PackedColor);
				}
			}
		}
	}

	void SolidSphere(const FVector& Center, const float Radius, const int32 Segments, const FColor& Color, const EDepthTest Depth)
	{
		using namespace UE::DebugDraw::Private;
		if (!IsEnabled())
		{
			return;
		}

		// UV sphere parameterization: longitude [0, 2*PI) split into NumLon slices, latitude [0, PI] (north pole to south pole) split into NumLat bands.
		// Each (lat, lon) cell emits 2 outward-facing triangles.
		// Pole bands degenerate (one edge collapses to the pole point) but that produces zero-area triangles which the rasterizer drops cheaply
		// - simpler than fan-handling the poles.
		// SphereMaxSides cap mirrors wireframe Sphere so the per-sphere triangle count (NumLat * NumLon * 2) stays bounded for large Segments.
		// Example: 24-segment solid sphere uncapped = 576 triangles; capped at 12 = 144.
		// Cap is itself clamped to >= MinCircleSides at use so a misconfigured value cannot produce degenerate geometry.
		// NumLat = SphereMaxSides/2 preserves the 2:1 longitude:latitude aspect ratio; floor at MinSphereLatBands avoids a pole-only degenerate.
		const int32 SphereMaxSides = FMath::Max(GSphereMaxSides, MinCircleSides);
		const int32 NumLon = FMath::Min(ScaleSegments(Segments, MinCircleSides), SphereMaxSides);
		const int32 NumLat = FMath::Min(ScaleSegments(Segments / 2, MinSphereLatBands), FMath::Max(SphereMaxSides / 2, MinSphereLatBands));

		// Cached unit-circle tables replace per-frame trig.
		// PhiRing covers the full longitude circle (2*PI / NumLon step).
		// ThetaRing covers latitudes [0, PI] - encoded by treating (2 * NumLat) as the segment count so theta_i = (2*PI / (2 * NumLat)) * i = PI * i / NumLat.
		const TConstArrayView<FVector2f> PhiRing = GetUnitCircleTable(NumLon);
		const TConstArrayView<FVector2f> ThetaRing = GetUnitCircleTable(2 * NumLat);

		// 2 triangles per cell, NumLat * NumLon cells.
		// Single batched reservation.
		// Single-sided: under WD-Translucent CM_CW back-face culling the sphere is visible only from outside.
		// Inside-camera is not a supported viewing case for this debug pipeline.
		const int32 NumTris = NumLat * NumLon * 2;
		const FTriangleSubmission Sub = ResolveTriangleSubmission(Color, Depth);
		const int32 BaseSlot = ReserveTriangleSlots(*Sub.Pool, NumTris);
		if (BaseSlot != INDEX_NONE)
		{
			int32 Slot = BaseSlot;

			for (int32 LatIdx = 0; LatIdx < NumLat; ++LatIdx)
			{
				const float CosT1 = ThetaRing[LatIdx].X;
				const float SinT1 = ThetaRing[LatIdx].Y;
				const float CosT2 = ThetaRing[LatIdx + 1].X;
				const float SinT2 = ThetaRing[LatIdx + 1].Y;

				for (int32 LonIdx = 0; LonIdx < NumLon; ++LonIdx)
				{
					const float CosP1 = PhiRing[LonIdx].X;
					const float SinP1 = PhiRing[LonIdx].Y;
					const float CosP2 = PhiRing[LonIdx + 1].X;
					const float SinP2 = PhiRing[LonIdx + 1].Y;

					const FVector V00 = Center + Radius * FVector(SinT1 * CosP1, SinT1 * SinP1, CosT1);
					const FVector V01 = Center + Radius * FVector(SinT1 * CosP2, SinT1 * SinP2, CosT1);
					const FVector V10 = Center + Radius * FVector(SinT2 * CosP1, SinT2 * SinP1, CosT2);
					const FVector V11 = Center + Radius * FVector(SinT2 * CosP2, SinT2 * SinP2, CosT2);

					// CCW from outside (normal = (P - Center) / Radius).
					WriteTriangleSlot(*Sub.Pool, Slot++, V00, V01, V11, Sub.PackedColor);
					WriteTriangleSlot(*Sub.Pool, Slot++, V00, V11, V10, Sub.PackedColor);
				}
			}
		}

		// Outline = UV-grid wireframe (the same wireframe Sphere() emits), alpha clamped opaque to match SolidBox semantics.
		// Gated by UE.DebugDraw.SolidOutline.
		// Pass the original `Segments` (not scaled NumLon) so that Sphere() applies SegmentMultiplier exactly once, matching the fill segment count.
		if (GSolidOutline != 0)
		{
			FColor OutlineColor = Color;
			OutlineColor.A = OpaqueAlpha;
			Sphere(Center, Radius, Segments, OutlineColor, HairlineThickness, Depth);
		}
	}

	void SolidCylinder(const FVector& Start, const FVector& End, const float Radius, const int32 Segments, const FColor& Color, const EDepthTest Depth)
	{
		using namespace UE::DebugDraw::Private;
		if (!IsEnabled())
		{
			return;
		}

		const int32 NumSegments = ScaleSegments(Segments, MinCircleSides);

		FVector Axis = (End - Start).GetSafeNormal();
		if (Axis.IsZero())
		{
			Axis = FVector(0.f, 0.f, 1.f);
		}
		FVector Perp1, Perp2;
		Axis.FindBestAxisVectors(Perp1, Perp2);

		// 4 triangles per segment: 2 wall + 1 end cap + 1 start cap.
		// Single batched reservation.
		// Single-sided: under WD-Translucent CM_CW back-face culling the cylinder is visible only from outside.
		// Inside-camera is not a supported viewing case.
		const int32 NumTris = NumSegments * 4;
		const FTriangleSubmission Sub = ResolveTriangleSubmission(Color, Depth);
		const int32 BaseSlot = ReserveTriangleSlots(*Sub.Pool, NumTris);
		if (BaseSlot != INDEX_NONE)
		{
			int32 Slot = BaseSlot;

			// Cached unit-circle table replaces per-iteration FMath::SinCos.
			// Hoist Perp1 * Radius / Perp2 * Radius out of the loop.
			const TConstArrayView<FVector2f> Ring = GetUnitCircleTable(NumSegments);
			const FVector Perp1Scaled = Perp1 * Radius;
			const FVector Perp2Scaled = Perp2 * Radius;
			FVector R1 = Perp1Scaled; // Ring[0] = (1, 0).

			for (int32 i = 0; i < NumSegments; ++i)
			{
				const FVector R2 = Perp1Scaled * Ring[i + 1].X + Perp2Scaled * Ring[i + 1].Y;

				const FVector S1 = Start + R1, S2 = Start + R2;
				const FVector E1 = End + R1, E2 = End + R2;

				// Wall: 2 triangles per quad.
				// Wound so the right-hand-rule cross of (V1-V0, V2-V0) points INWARD (toward the cylinder axis),
				// which under UE's CCW-front + CM_CW convention makes the triangle front-facing from outside the cylinder.
				WriteTriangleSlot(*Sub.Pool, Slot++, S1, E2, E1, Sub.PackedColor);
				WriteTriangleSlot(*Sub.Pool, Slot++, S1, S2, E2, Sub.PackedColor);
				// End-side cap: triangle fan from End.
				// Normal points along +Axis.
				WriteTriangleSlot(*Sub.Pool, Slot++, End, E1, E2, Sub.PackedColor);
				// Start-side cap: triangle fan from Start.
				// Normal points along -Axis (winding flipped).
				WriteTriangleSlot(*Sub.Pool, Slot++, Start, S2, S1, Sub.PackedColor);

				R1 = R2;
			}
		}

		// Gated by UE.DebugDraw.SolidOutline.
		// Pass the original `Segments` so Cylinder() applies SegmentMultiplier exactly once.
		if (GSolidOutline != 0)
		{
			FColor OutlineColor = Color;
			OutlineColor.A = OpaqueAlpha;
			Cylinder(Start, End, Radius, Segments, OutlineColor, HairlineThickness, Depth);
		}
	}

	void SolidCapsule(const FVector& Center, const float HalfHeight, const float Radius, const FQuat& Rotation, const FColor& Color, const EDepthTest Depth)
	{
		using namespace UE::DebugDraw::Private;
		if (!IsEnabled())
		{
			return;
		}

		// Match the wireframe Capsule's segment count for visual consistency between fill and outline.
		// Both scale uniformly with UE.DebugDraw.SegmentMultiplier.
		const int32 NumSides = ScaleSegments(DefaultCapsuleSides, MinCircleSides);
		const int32 NumLat = ScaleSegments(DefaultCapsuleSides / 2, MinSphereLatBands); // Latitudes per hemisphere.

		const FMatrix Axes = FQuatRotationTranslationMatrix(Rotation, FVector::ZeroVector);
		const FVector AxisX = Axes.GetScaledAxis(EAxis::X);
		const FVector AxisY = Axes.GetScaledAxis(EAxis::Y);
		const FVector AxisZ = Axes.GetScaledAxis(EAxis::Z);

		// Same convention as the wireframe Capsule: cylinder spans BottomEnd to TopEnd, hemispheres cap each end with matching radius.
		const float HalfAxis = FMath::Max<float>(HalfHeight - Radius, 1.f);
		const FVector TopEnd = Center + HalfAxis * AxisZ;
		const FVector BottomEnd = Center - HalfAxis * AxisZ;

		// Pre-compute the radial (XY-plane) ring once.
		// NumSides+1 entries so we can index LonIdx and LonIdx+1 without modulo.
		// Same ring is reused by all 3 sub-shapes (cyl wall, top hemi, bottom hemi); cache the materialized
		// FVector locally rather than the unit-circle pairs (the (Cos, Sin) values themselves come from the shared cache).
		const TConstArrayView<FVector2f> CapsuleRing = GetUnitCircleTable(NumSides);
		TArray<FVector, TInlineAllocator<48>> RadialRing;
		RadialRing.SetNumUninitialized(NumSides + 1);
		for (int32 LonIdx = 0; LonIdx <= NumSides; ++LonIdx)
		{
			RadialRing[LonIdx] = AxisX * CapsuleRing[LonIdx].X + AxisY * CapsuleRing[LonIdx].Y;
		}

		// Total triangle count: cyl wall (2 per side) + 2 hemispheres (NumLat * NumSides * 2 each).
		// Single-sided: under WD-Translucent CM_CW back-face culling the capsule is visible only from outside.
		// Inside-camera is not a supported viewing case.
		const int32 NumTris = (NumSides * 2) + (NumLat * NumSides * 2 * 2);
		const FTriangleSubmission Sub = ResolveTriangleSubmission(Color, Depth);
		const int32 BaseSlot = ReserveTriangleSlots(*Sub.Pool, NumTris);
		if (BaseSlot != INDEX_NONE)
		{
			int32 Slot = BaseSlot;

			// Cylinder wall.
			for (int32 i = 0; i < NumSides; ++i)
			{
				const FVector& R1 = RadialRing[i];
				const FVector& R2 = RadialRing[i + 1];
				const FVector T1 = TopEnd + Radius * R1, T2 = TopEnd + Radius * R2;
				const FVector B1 = BottomEnd + Radius * R1, B2 = BottomEnd + Radius * R2;
				WriteTriangleSlot(*Sub.Pool, Slot++, B1, T1, T2, Sub.PackedColor);
				WriteTriangleSlot(*Sub.Pool, Slot++, B1, T2, B2, Sub.PackedColor);
			}

			// Top hemisphere: latitude theta = 0 at the +AxisZ pole, PI/2 at the seam ring.
			// Point = TopEnd + Radius * (AxisZ * cos(theta) + Radial * sin(theta)).
			// theta_i = (PI/2 / NumLat) * i; encoded by treating (4 * NumLat) as the segment count so theta_i = (2*PI / (4 * NumLat)) * i = PI * i / (2 * NumLat).
			const TConstArrayView<FVector2f> ThetaRing = GetUnitCircleTable(4 * NumLat);
			for (int32 LatIdx = 0; LatIdx < NumLat; ++LatIdx)
			{
				const float CosT1 = ThetaRing[LatIdx].X;
				const float SinT1 = ThetaRing[LatIdx].Y;
				const float CosT2 = ThetaRing[LatIdx + 1].X;
				const float SinT2 = ThetaRing[LatIdx + 1].Y;

				for (int32 LonIdx = 0; LonIdx < NumSides; ++LonIdx)
				{
					const FVector& R1 = RadialRing[LonIdx];
					const FVector& R2 = RadialRing[LonIdx + 1];
					const FVector V00 = TopEnd + Radius * (AxisZ * CosT1 + R1 * SinT1);
					const FVector V01 = TopEnd + Radius * (AxisZ * CosT1 + R2 * SinT1);
					const FVector V10 = TopEnd + Radius * (AxisZ * CosT2 + R1 * SinT2);
					const FVector V11 = TopEnd + Radius * (AxisZ * CosT2 + R2 * SinT2);
					WriteTriangleSlot(*Sub.Pool, Slot++, V00, V01, V11, Sub.PackedColor);
					WriteTriangleSlot(*Sub.Pool, Slot++, V00, V11, V10, Sub.PackedColor);
				}
			}

			// Bottom hemisphere: pole at BottomEnd - Radius * AxisZ.
			// Winding flips relative to top.
			// Reuses the same ThetaRing (theta sweep is identical, only the sign of AxisZ flips in the position math).
			for (int32 LatIdx = 0; LatIdx < NumLat; ++LatIdx)
			{
				const float CosT1 = ThetaRing[LatIdx].X;
				const float SinT1 = ThetaRing[LatIdx].Y;
				const float CosT2 = ThetaRing[LatIdx + 1].X;
				const float SinT2 = ThetaRing[LatIdx + 1].Y;

				for (int32 LonIdx = 0; LonIdx < NumSides; ++LonIdx)
				{
					const FVector& R1 = RadialRing[LonIdx];
					const FVector& R2 = RadialRing[LonIdx + 1];
					const FVector V00 = BottomEnd + Radius * (-AxisZ * CosT1 + R1 * SinT1);
					const FVector V01 = BottomEnd + Radius * (-AxisZ * CosT1 + R2 * SinT1);
					const FVector V10 = BottomEnd + Radius * (-AxisZ * CosT2 + R1 * SinT2);
					const FVector V11 = BottomEnd + Radius * (-AxisZ * CosT2 + R2 * SinT2);
					// Reversed winding so outward normal points away from BottomEnd's hemisphere center.
					WriteTriangleSlot(*Sub.Pool, Slot++, V00, V11, V01, Sub.PackedColor);
					WriteTriangleSlot(*Sub.Pool, Slot++, V00, V10, V11, Sub.PackedColor);
				}
			}
		}

		// Gated by UE.DebugDraw.SolidOutline.
		if (GSolidOutline != 0)
		{
			FColor OutlineColor = Color;
			OutlineColor.A = OpaqueAlpha;
			Capsule(Center, HalfHeight, Radius, Rotation, OutlineColor, HairlineThickness, Depth);
		}
	}

	void SolidCone(const FVector& Origin,
		const FVector& Direction,
		const float Length,
		const float AngleWidth,
		const float AngleHeight,
		const int32 NumSides,
		const FColor& Color,
		const EDepthTest Depth)
	{
		using namespace UE::DebugDraw::Private;
		if (!IsEnabled())
		{
			return;
		}

		// Same vertex parameterization as the wireframe Cone - rim points lie on a unit sphere bounded by the
		// elliptical solid angle (full cone angles AngleWidth/AngleHeight); FMath::Sin(0.5f * Angle) halves them for the rim math.
		// NumSides stays the user-facing value; ScaledSides feeds fill geometry so the outline call below re-applies SegmentMultiplier exactly once via Cone().
		const int32 ScaledSides = ScaleSegments(NumSides, MinCircleSides);
		const float Angle1 = FMath::Clamp<float>(AngleHeight, UE_KINDA_SMALL_NUMBER, (UE_PI - UE_KINDA_SMALL_NUMBER));
		const float Angle2 = FMath::Clamp<float>(AngleWidth, UE_KINDA_SMALL_NUMBER, (UE_PI - UE_KINDA_SMALL_NUMBER));
		const float SinX_2 = FMath::Sin(0.5f * Angle1);
		const float SinY_2 = FMath::Sin(0.5f * Angle2);
		const float SinSqX_2 = SinX_2 * SinX_2;
		const float SinSqY_2 = SinY_2 * SinY_2;

		TArray<FVector, TInlineAllocator<64>> ConeVerts;
		ConeVerts.AddUninitialized(ScaledSides);

		// Thi = (2*PI / ScaledSides) * i; cache lookup replaces FMath::Sin(Thi) / FMath::Cos(Thi).
		const TConstArrayView<FVector2f> ThiRing = GetUnitCircleTable(ScaledSides);
		for (int32 i = 0; i < ScaledSides; ++i)
		{
			const float Phi = FMath::Atan2(ThiRing[i].Y * SinY_2, ThiRing[i].X * SinX_2);
			float SinPhi, CosPhi;
			FMath::SinCos(&SinPhi, &CosPhi, Phi);
			const float SinSqPhi = SinPhi * SinPhi;
			const float CosSqPhi = CosPhi * CosPhi;

			const float RSq = SinSqX_2 * SinSqY_2 / (SinSqX_2 * SinSqPhi + SinSqY_2 * CosSqPhi);
			const float R = FMath::Sqrt(RSq);
			const float Sqr = FMath::Sqrt(1 - RSq);
			const float Alpha = R * CosPhi;
			const float Beta = R * SinPhi;

			ConeVerts[i].X = (1 - 2 * RSq);
			ConeVerts[i].Y = 2 * Sqr * Alpha;
			ConeVerts[i].Z = 2 * Sqr * Beta;
		}

		FVector YAxis, ZAxis;
		const FVector DirectionNorm = Direction.GetSafeNormal();
		DirectionNorm.FindBestAxisVectors(YAxis, ZAxis);
		const FMatrix ConeToWorld = FScaleMatrix(FVector(Length)) * FMatrix(DirectionNorm, YAxis, ZAxis, Origin);
		const FVector Apex = ConeToWorld.GetOrigin();

		// Transform rim into world space; compute centroid for the base cap fan.
		// The centroid works for both circular and elliptical cones (and for the spherical-cone case where the rim is on a unit sphere arc rather than a flat plane)
		// - the cap is a triangle fan from this average point even if the underlying surface is slightly curved.
		TArray<FVector, TInlineAllocator<64>> WorldRim;
		WorldRim.AddUninitialized(ScaledSides);
		FVector RimCentroid = FVector::ZeroVector;
		for (int32 i = 0; i < ScaledSides; ++i)
		{
			WorldRim[i] = ConeToWorld.TransformPosition(ConeVerts[i]);
			RimCentroid += WorldRim[i];
		}
		RimCentroid /= static_cast<float>(ScaledSides);

		// 2 triangles per side (lateral + base cap).
		// Single-sided: under WD-Translucent CM_CW back-face culling the cone is visible only from outside.
		// Single batched reservation.
		const int32 NumTris = ScaledSides * 2;
		const FTriangleSubmission Sub = ResolveTriangleSubmission(Color, Depth);
		const int32 BaseSlot = ReserveTriangleSlots(*Sub.Pool, NumTris);
		if (BaseSlot != INDEX_NONE)
		{
			int32 Slot = BaseSlot;
			// Two triangles per slice.
			// The vertex orderings below are chosen so that under WD-Translucent CM_CW back-face culling, both faces are visible from the side a user 
			// typically inspects the cone from (lateral from outside the cone, base cap from past the rim looking back toward the apex).
			// Note that the lateral triangle and the base cap intentionally use OPPOSITE rim vertex orders: (V2, V1) for the lateral and (V1, V2) for the cap.
			// Their outward normals point in different hemispheres (radial outward for the lateral, along +Direction for the cap)
			// and both windings need to be CCW from each face's outward side.
			// FindBestAxisVectors fixes the YAxis/ZAxis basis deterministically, so the empirical winding is stable across runs; if you change the rim parameterization,
			// re-test the cone in WD-Translucent to confirm both faces remain visible from outside.
			for (int32 i = 0; i < ScaledSides; ++i)
			{
				const FVector& V1 = WorldRim[i];
				const FVector& V2 = WorldRim[(i + 1) % ScaledSides];
				WriteTriangleSlot(*Sub.Pool, Slot++, Apex,        V2, V1, Sub.PackedColor); // Lateral surface.
				WriteTriangleSlot(*Sub.Pool, Slot++, RimCentroid, V1, V2, Sub.PackedColor); // Base cap.
			}
		}

		// Wireframe outline matching SolidBox/etc semantics: alpha clamped opaque so a translucent caller still gets a readable cone silhouette.
		// Gated by UE.DebugDraw.SolidOutline.
		// Pass the original `NumSides` (not ScaledSides) so Cone() applies SegmentMultiplier exactly once.
		if (GSolidOutline != 0)
		{
			FColor OutlineColor = Color;
			OutlineColor.A = OpaqueAlpha;
			Cone(Origin, Direction, Length, AngleWidth, AngleHeight, NumSides, OutlineColor, HairlineThickness, Depth);
		}
	}

	void SolidCircle(const FVector& Center, const FVector& UpAxis, const float Radius, const int32 NumSides, const FColor& Color, const EDepthTest Depth)
	{
		using namespace UE::DebugDraw::Private;
		if (!IsEnabled())
		{
			return;
		}

		const int32 NumSegments = ScaleSegments(NumSides, MinSphereLatBands);

		FVector AxisZ = UpAxis.GetSafeNormal();
		if (AxisZ.IsNearlyZero())
		{
			AxisZ = FVector::UpVector;
		}
		FVector AxisX, AxisY;
		AxisZ.FindBestAxisVectors(AxisX, AxisY);

		// Triangle fan from Center.
		// CCW from +UpAxis side so the outward normal points along +UpAxis.
		// Single-sided: under WD-Translucent the back face (-UpAxis) is culled.
		// Single batched reservation.
		const FTriangleSubmission Sub = ResolveTriangleSubmission(Color, Depth);
		const int32 BaseSlot = ReserveTriangleSlots(*Sub.Pool, NumSegments);
		if (BaseSlot != INDEX_NONE)
		{
			int32 Slot = BaseSlot;
			// Cached unit-circle table replaces per-iteration FMath::SinCos.
			// Hoist AxisX * Radius / AxisY * Radius out of the loop.
			const TConstArrayView<FVector2f> Ring = GetUnitCircleTable(NumSegments);
			const FVector AxisXScaled = AxisX * Radius;
			const FVector AxisYScaled = AxisY * Radius;
			FVector Prev = Center + AxisXScaled;
			for (int32 i = 0; i < NumSegments; ++i)
			{
				const FVector Curr = Center + AxisXScaled * Ring[i + 1].X + AxisYScaled * Ring[i + 1].Y;
				WriteTriangleSlot(*Sub.Pool, Slot++, Center, Prev, Curr, Sub.PackedColor);
				Prev = Curr;
			}
		}

		// Gated by UE.DebugDraw.SolidOutline.
		// Pass the original `NumSides` so Circle() applies SegmentMultiplier exactly once, matching the fill segment count.
		if (GSolidOutline != 0)
		{
			FColor OutlineColor = Color;
			OutlineColor.A = OpaqueAlpha;
			Circle(Center, UpAxis, Radius, NumSides, OutlineColor, HairlineThickness, Depth);
		}
	}

	void Frustum(const FMatrix& FrustumToWorld, const FColor& Color, const float Thickness, const EDepthTest Depth)
	{
		using namespace UE::DebugDraw::Private;
		if (!IsEnabled())
		{
			return;
		}

		FVector Vertices[2][2][2];
		for (uint32 Z = 0; Z < 2; ++Z)
		{
			for (uint32 Y = 0; Y < 2; ++Y)
			{
				for (uint32 X = 0; X < 2; ++X)
				{
					const FVector4 Unprojected = FrustumToWorld.TransformFVector4(FVector4(
						(X ? -1.0f : 1.0f),
						(Y ? -1.0f : 1.0f),
						(Z ? 0.0f : 1.0f),
						1.0f));
					Vertices[X][Y][Z] = FVector(Unprojected) / Unprojected.W;
				}
			}
		}

		// 12 edges: 4 along Z, 4 along Y, 4 along X.
		// Single batched reservation.
		const FLineRouting Sub = ResolveLineRouting(Color, Depth);
		const int32 BaseSlot = ReserveLineSlots(*Sub.Pool, 12);
		if (BaseSlot != INDEX_NONE)
		{
			int32 Slot = BaseSlot;
			WriteLineSlot(*Sub.Pool, Slot++, Vertices[0][0][0], Vertices[0][0][1], Thickness, Sub.PackedColor);
			WriteLineSlot(*Sub.Pool, Slot++, Vertices[1][0][0], Vertices[1][0][1], Thickness, Sub.PackedColor);
			WriteLineSlot(*Sub.Pool, Slot++, Vertices[0][1][0], Vertices[0][1][1], Thickness, Sub.PackedColor);
			WriteLineSlot(*Sub.Pool, Slot++, Vertices[1][1][0], Vertices[1][1][1], Thickness, Sub.PackedColor);

			WriteLineSlot(*Sub.Pool, Slot++, Vertices[0][0][0], Vertices[0][1][0], Thickness, Sub.PackedColor);
			WriteLineSlot(*Sub.Pool, Slot++, Vertices[1][0][0], Vertices[1][1][0], Thickness, Sub.PackedColor);
			WriteLineSlot(*Sub.Pool, Slot++, Vertices[0][0][1], Vertices[0][1][1], Thickness, Sub.PackedColor);
			WriteLineSlot(*Sub.Pool, Slot++, Vertices[1][0][1], Vertices[1][1][1], Thickness, Sub.PackedColor);

			WriteLineSlot(*Sub.Pool, Slot++, Vertices[0][0][0], Vertices[1][0][0], Thickness, Sub.PackedColor);
			WriteLineSlot(*Sub.Pool, Slot++, Vertices[0][1][0], Vertices[1][1][0], Thickness, Sub.PackedColor);
			WriteLineSlot(*Sub.Pool, Slot++, Vertices[0][0][1], Vertices[1][0][1], Thickness, Sub.PackedColor);
			WriteLineSlot(*Sub.Pool, Slot, Vertices[0][1][1], Vertices[1][1][1], Thickness, Sub.PackedColor);
		}
	}

	void Text(const FVector& WorldPosition,
		FStringView InText,
		const FColor& InColor,
		const float ScreenSizePx,
		const EDepthTest InDepth,
		const FVector2f ScreenSpaceOffsetPx,
		const FColor ShadowColor,
		const EFrustumCullPolicy FrustumCullPolicy)
	{
		using namespace UE::DebugDraw::Private;

		// Stats are diagnostic-only. Gating on GTextLogStats keeps the common-case (stats off) hot path free of atomic RMW traffic.
		// Also avoids an AutoRTFM closed-code atomic hazard - this branch runs before the AutoRTFM::Open below, so an
		// unconditional fetch_add here would fire from inside a Verse / Mass transaction.
		const bool bStatsEnabled = GTextLogStats != 0;

		if (bStatsEnabled)
		{
			AutoRTFM::Open([]() { GTextStats.Submitted.fetch_add(1, std::memory_order_relaxed); });
		}

		if (!IsEnabled() || GTextEnabled == 0 || !IsGlyphTableBaked() || InText.IsEmpty())
		{
			if (bStatsEnabled)
			{
				AutoRTFM::Open([]() { GTextStats.SourceCulled.fetch_add(1, std::memory_order_relaxed); });
			}
			return;
		}

		// Honor the submission-level overrides (TransparencyEnabled / WorldDepthEnabled CVars) the same way
		// Line() and Triangle() do. Without this, the text path bypasses the WorldDepthEnabled 0 reroute and
		// labels stay on the depth-tested tier even when the user disabled WorldDepth globally.
		EDepthTest Depth = InDepth;
		FColor Color = InColor;
		ApplySubmissionOverrides(Depth, Color);

		// Single acquire-load of the view-cache index so the distance cull's origin and the frustum cull's
		// matrix+count come from the same RT publish.
		const int32 ViewCacheIdx = GCachedViewProjIdx.load(std::memory_order_acquire);

		if (GTextMaxDistance > 0.0f)
		{
			const FVector3f& ViewOrigin = GCachedViewOrigins[ViewCacheIdx];
			const FVector3f Anchor(static_cast<float>(WorldPosition.X), static_cast<float>(WorldPosition.Y), static_cast<float>(WorldPosition.Z));
			const float MaxDistSq = GTextMaxDistance * GTextMaxDistance;
			if (FVector3f::DistSquared(ViewOrigin, Anchor) > MaxDistSq)
			{
				if (bStatsEnabled)
				{
					AutoRTFM::Open([]() { GTextStats.DistanceCulled.fetch_add(1, std::memory_order_relaxed); });
				}
				return;
			}
		}

		// Frustum cull. ActiveViewCount == 0 (no view yet) or > 1 (multi-view) skips: identity-matrix garbage and per-view false negatives respectively.
		// EFrustumCullPolicy::Skip lets pre-culling callers opt out (avoids the CaptureFrameContext multi-view-family publish race).
		if (FrustumCullPolicy == EFrustumCullPolicy::Apply && GCachedActiveViewCounts[ViewCacheIdx] == 1)
		{
			const FMatrix44f& ViewProj = GCachedViewProjMatrices[ViewCacheIdx];
			const FVector4f Clip = ViewProj.TransformFVector4(FVector4f(
				static_cast<float>(WorldPosition.X),
				static_cast<float>(WorldPosition.Y),
				static_cast<float>(WorldPosition.Z),
				1.0f));
			if (Clip.W > UE_KINDA_SMALL_NUMBER)
			{
				const float NdcX = Clip.X / Clip.W;
				const float NdcY = Clip.Y / Clip.W;
				// 10% NDC margin absorbs one-frame view-matrix lag.
				if (FMath::Abs(NdcX) > 1.1f || FMath::Abs(NdcY) > 1.1f)
				{
					if (bStatsEnabled)
					{
						AutoRTFM::Open([]() { GTextStats.FrustumCulled.fetch_add(1, std::memory_order_relaxed); });
					}
					return;
				}
			}
			// Clip.W <= 0: let through; the GPU will clip.
		}

		// Measure pass: resolve each codepoint's glyph entry, accumulate the cursor, stash per-glyph layout
		// metadata in an inline-allocated stack array. 256-element inline budget covers >95% of debug labels;
		// strings beyond that fall back to heap allocation (rare).
		// Stack-local writes are not transactional state and require no AutoRTFM coverage.
		struct FGlyphLayout
		{
			FVector2f ScreenOffsetPx;
			FVector2f ScreenSizePx;
			FVector2f UvMin;
			FVector2f UvMax;
			uint8 AtlasPage;
		};
		TArray<FGlyphLayout, TInlineAllocator<256>> Layouts;
		Layouts.Reserve(FMath::Min(InText.Len(), 256));

		// Bake produces glyph metrics at the configured pixel size; rescale to the caller's screen pixel height.
		const float SizeScale = ScreenSizePx / static_cast<float>(FMath::Max(GTextFontSize, 1));
		// Line height: ~1.2x font size matches typical typography leading.
		const float LineHeightPx = ScreenSizePx * 1.2f;
		float CursorX = 0.0f;
		float CursorY = 0.0f;

		for (int32 Idx = 0; Idx < InText.Len(); ++Idx)
		{
			const TCHAR Ch = InText[Idx];

			// Newline handling: advance Y / reset X. \r is silently dropped (handles "\r\n" line endings).
			if (Ch == TEXT('\n'))
			{
				CursorY += LineHeightPx;
				CursorX = 0.0f;
				continue;
			}
			if (Ch == TEXT('\r'))
			{
				continue;
			}

			const FSdfGlyphFontAtlasData& Glyph = GetGlyphTableEntry(Ch);
			if (!Glyph.Valid)
			{
				// Defensive: GetGlyphTableEntry already substitutes the '?' placeholder for unmapped codepoints,
				// and BakeGlyphTable_GT fails fast if the placeholder is invalid - so this branch is unreachable
				// in normal post-bake usage. If we ever do reach it, advance the cursor by a fallback width so a
				// missing glyph produces a visible gap (zero-width skip would shift every following character left).
				const float FallbackAdvance = ScreenSizePx * 0.5f;
				CursorX += FallbackAdvance;
				continue;
			}

			FGlyphLayout L;
			// ScreenSpaceOffsetPx is a global pixel shift applied to every glyph of this string. Used by
			// callers to render a shadow pass at (+1, +1) before the main pass, etc.
			L.ScreenOffsetPx = FVector2f(
				CursorX + Glyph.Metrics.BearingX * SizeScale + ScreenSpaceOffsetPx.X,
				CursorY - Glyph.Metrics.BearingY * SizeScale + ScreenSpaceOffsetPx.Y);
			L.ScreenSizePx = FVector2f(
				Glyph.Metrics.Width * SizeScale,
				Glyph.Metrics.Height * SizeScale);
			// UVs in atlas-pixel space. The vertex shader normalizes by the per-draw AtlasPageSizePx uniform.
			L.UvMin = FVector2f(Glyph.StartU, Glyph.StartV);
			L.UvMax = FVector2f(static_cast<float>(Glyph.StartU + Glyph.USize), static_cast<float>(Glyph.StartV + Glyph.VSize));
			L.AtlasPage = Glyph.TextureIndex;
			Layouts.Add(MoveTemp(L));

			// Typographic advance from FShapedGlyphEntry::XAdvance (captured at bake).
			// Falls back to BearingX + Width when the bake did not produce an advance (degenerate glyph).
			// Kerning pairs are not captured by the single-character bake; that is a follow-up if spacing is visibly tight.
			// Out-of-range codepoints route to OutOfRangeAdvanceSlot (NUL) which the bake never populates; the AdvanceX == 0 fallback path then picks up Glyph.Metrics.
			// The NUL slot must stay zero - anyone pre-populating GGlyphAdvanceX[OutOfRangeAdvanceSlot] would silently disable the fallback.
			constexpr TCHAR OutOfRangeAdvanceSlot = 0;
			const TCHAR AdvanceLookup = (Ch < static_cast<TCHAR>(GlyphTableSize)) ? Ch : OutOfRangeAdvanceSlot;
			const int16 AdvanceX = GGlyphAdvanceX[AdvanceLookup];
			const float Advance = AdvanceX != 0 ? static_cast<float>(AdvanceX) : (Glyph.Metrics.BearingX + Glyph.Metrics.Width);
			CursorX += Advance * SizeScale;
		}

		const int32 NumGlyphs = Layouts.Num();
		if (NumGlyphs == 0)
		{
			return;
		}

		FTextGlyphPool& Pool = GetTextGlyphPool(RouteTier(Depth, Color));
		const FVector3f AnchorWorldF(static_cast<float>(WorldPosition.X), static_cast<float>(WorldPosition.Y), static_cast<float>(WorldPosition.Z));
		const uint32 PackedColor = PackColorR8G8B8A8(Color);
		// PackedShadowColor with alpha == 0 disables the in-shader shadow composite. Callers that want a shadow
		// pass an opaque color (e.g. FColor::Black); the PS samples the atlas twice and composites behind the main glyph.
		const uint32 PackedShadowColor = PackColorR8G8B8A8(ShadowColor);

		// Mirrors ReserveLineSlots / FLabelPool::Add: pool reservation + slot writes stay inside Open and are
		// intentionally NOT rolled back on transaction abort. Culls + measure above are closed code.
		AutoRTFM::Open([&]()
		{
			// One fetch_add per string; int64 promotion guards against int32 wraparound under sustained overflow.
			const int32 BaseSlot = Pool.WriteCursor.fetch_add(NumGlyphs, std::memory_order_relaxed);
			const int64 EndSlot = static_cast<int64>(BaseSlot) + static_cast<int64>(NumGlyphs);
			if (BaseSlot < 0 || EndSlot > Pool.Storage.Num())
			{
				// Drop the whole string; partial emit would look like a bug.
				Pool.bOverflowed.store(1, std::memory_order_relaxed);
				if (bStatsEnabled)
				{
					GTextStats.Overflowed.fetch_add(1, std::memory_order_relaxed);
				}
				return;
			}
			if (bStatsEnabled)
			{
				GTextStats.GlyphsWritten.fetch_add(NumGlyphs, std::memory_order_relaxed);
			}

			for (int32 i = 0; i < NumGlyphs; ++i)
			{
				const FGlyphLayout& L = Layouts[i];
				FGpuTextGlyph& Slot = Pool.Storage[BaseSlot + i];
				Slot.AnchorWorld = AnchorWorldF;
				Slot.PackedColor = PackedColor;
				Slot.ScreenOffsetPx = L.ScreenOffsetPx;
				Slot.ScreenSizePx = L.ScreenSizePx;
				Slot.UvMin = L.UvMin;
				Slot.UvMax = L.UvMax;
				Slot.PackedShadowColor = PackedShadowColor;
				Slot.AtlasPage = L.AtlasPage;
				Slot.Pad0 = 0;
				Slot.Pad1 = 0;
			}
		});
	}

	bool FFrameContext::IsInFrustum(const FVector& Anchor) const
	{
		if (ActiveViewCount != 1)
		{
			return true;
		}
		const FVector4f Clip = ViewProj.TransformFVector4(FVector4f(static_cast<float>(Anchor.X), static_cast<float>(Anchor.Y), static_cast<float>(Anchor.Z), 1.0f));
		if (Clip.W <= UE_KINDA_SMALL_NUMBER)
		{
			// Behind near plane; stricter than Text()'s GT cull which lets W <= 0 through for the GPU to clip.
			return false;
		}
		const float NdcX = Clip.X / Clip.W;
		const float NdcY = Clip.Y / Clip.W;
		// 10% NDC margin absorbs one-frame view-matrix lag; same constant Text() uses.
		return FMath::Abs(NdcX) <= 1.1f && FMath::Abs(NdcY) <= 1.1f;
	}

	FFrameContext CaptureFrameContext()
	{
		using namespace UE::DebugDraw::Private;
		// Single acquire-load of the publish index so ViewOrigin / ViewProj / ActiveViewCount all come from the same RT publish.
		// Separate accessor calls used to allow a torn read across the double-buffer slots.
		const int32 ReadIdx = GCachedViewProjIdx.load(std::memory_order_acquire);
		FFrameContext Ctx;
		Ctx.ViewOrigin = GCachedViewOrigins[ReadIdx];
		Ctx.ViewProj = GCachedViewProjMatrices[ReadIdx];
		Ctx.ActiveViewCount = GCachedActiveViewCounts[ReadIdx];
		// CVar-backed values (not double-buffered; included for caller ergonomics).
		Ctx.TextMaxDistance = UE::DebugDraw::Private::GTextMaxDistance;
		Ctx.TextFontSize = UE::DebugDraw::Private::GTextFontSize;
		return Ctx;
	}

	void Reset()
	{
		using namespace UE::DebugDraw::Private;

		// GT-only: writers in flight (worker threads between fetch_add and slot store) would overwrite slot 0 of the next frame if we zeroed the cursor under them.
		// The public threading contract requires submissions to complete before Reset is called (engine task-graph drain at OnEndFrame provides this for in-frame work).
		check(IsInGameThread());

		// Drop any in-flight game-thread submissions for this frame across all depth tiers.
		for (int32 TierIdx = 0; TierIdx < static_cast<int32>(EPoolTier::Count); ++TierIdx)
		{
			GetLinePool(static_cast<EPoolTier>(TierIdx)).Reset();
			GetTrianglePool(static_cast<EPoolTier>(TierIdx)).Reset();
			GetTextGlyphPool(static_cast<EPoolTier>(TierIdx)).Reset();
		}

		// Force the render thread to drop the previously snapshot data so the next view extension pass renders nothing.
		ENQUEUE_RENDER_COMMAND(DebugDrawReset)(
			[](FRHICommandListImmediate&)
			{
				FFrameData_RT& FrameData = GetFrameData_RT();
				for (int32 TierIdx = 0; TierIdx < static_cast<int32>(EPoolTier::Count); ++TierIdx)
				{
					FrameData.Lines[TierIdx].Reset();
					FrameData.Triangles[TierIdx].Reset();
					FrameData.TextGlyphs[TierIdx].Reset();
				}
				FrameData.TextAtlasPageTextures.Reset();
			});
	}

#endif // UE_DEBUG_RENDERING_ENABLED
}

//------------------------------------------------------------------------------------------
// Module lifecycle.
// FDebugDrawModule::StartupModule calls UE::DebugDraw::Private::Startup(); ShutdownModule calls Shutdown().
// The module class itself holds no DebugDraw state - all state lives in this private namespace.

namespace UE::DebugDraw::Private
{
// Compiled out when UE_DEBUG_RENDERING_ENABLED is off: the public API and label pool are no-ops there.
#if UE_DEBUG_RENDERING_ENABLED

	static TSharedPtr<FDebugDrawViewExtension, ESPMode::ThreadSafe> GDebugDrawViewExtension;
	static FDelegateHandle GPostEngineInitHandle;
	static FDelegateHandle GEndFrameHandle;

	static void OnPostEngineInit()
	{
		LLM_SCOPE_BYTAG(DebugDraw);

		GDebugDrawViewExtension = FSceneViewExtensions::NewExtension<FDebugDrawViewExtension>();

		// Bitmap glyph bake. Runs on the game thread once Slate is up.
		// If Slate is still unavailable (e.g. -nullrhi headless), the bake silently fails and Text() no-ops.
		BakeGlyphTable_GT();
	}

	// Auto-shrink window state. Tracks the largest demand seen across all tiers since the last grow event so a quiet
	// window of ShrinkObservationFrames collapses the CVar back down without thrashing on borderline workloads.
	struct FAutoShrinkWindow
	{
		int32 PeakDemandInWindow = 0;
		int32 FramesSinceGrow = 0;
	};
	static FAutoShrinkWindow GLineShrinkWindow;
	static FAutoShrinkWindow GTriangleShrinkWindow;
	static FAutoShrinkWindow GTextGlyphShrinkWindow;

	// 3 s at 60 fps; wide enough that sub-second demand spikes do not trigger shrink-then-regrow churn.
	static constexpr int32 ShrinkObservationFrames = 180;
	// Post-shrink capacity = ceil(peak * ShrinkHeadroom) so a slightly larger workload next frame does not re-overflow.
	static constexpr float ShrinkHeadroom = 1.5f;

	// After ShrinkObservationFrames quiet frames, shrink to ceil(peak * Headroom) but never below FloorCapacity
	// (max(GMinPoolCount, initial-allocation)). Returns true when InOutMax was reduced.
	static bool TickAutoShrink(FAutoShrinkWindow& Window,
		const int32 FrameMaxDemand,
		const bool bGrewThisFrame,
		int32& InOutMax,
		const int32 FloorCapacity,
		const TCHAR* PoolKindLabel)
	{
		if (bGrewThisFrame)
		{
			Window.PeakDemandInWindow = 0;
			Window.FramesSinceGrow = 0;
			return false;
		}

		Window.PeakDemandInWindow = FMath::Max(Window.PeakDemandInWindow, FrameMaxDemand);
		if (++Window.FramesSinceGrow < ShrinkObservationFrames)
		{
			return false;
		}

		// Window expired; decide whether to shrink.
		const int32 HeadroomTarget = FMath::CeilToInt(static_cast<float>(Window.PeakDemandInWindow) * ShrinkHeadroom);
		const int32 ShrinkTarget = FMath::Max(HeadroomTarget, FloorCapacity);
		bool bShrunk = false;
		if (ShrinkTarget < InOutMax)
		{
			UE_LOGF(LogDebugDraw, Log, "%hs: %ls pool auto-shrunk after %d quiet frames; peak demand %d, capacity %d -> %d (floor %d).",
				__FUNCTION__, PoolKindLabel, ShrinkObservationFrames, Window.PeakDemandInWindow, InOutMax, ShrinkTarget, FloorCapacity);
			InOutMax = ShrinkTarget;
			bShrunk = true;
		}

		// Reset in either case so we re-observe peak from scratch and do not log every subsequent frame.
		Window.PeakDemandInWindow = 0;
		Window.FramesSinceGrow = 0;
		return bShrunk;
	}

	static void OnEndFrame()
	{
		// Using DbgDraw_ keyword to easily A/B the legacy scene-proxy against the shader-pipeline.
		TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_Module_OnEndFrame);

		// Attribute the auto-grow / auto-shrink pool reallocations below to the DebugDraw tag; peak pool memory lives here.
		LLM_SCOPE_BYTAG(DebugDraw);

		// Snapshot, Reset, and pool resize all run on the game thread inside FCoreDelegates::OnEndFrame.
		// The engine task-graph drains in-frame parallel work before this delegate fires, so no writers are in flight here.
		// The submission threading contract (DebugDraw.h) names this barrier.
		check(IsInGameThread());

		// Drain label pool BEFORE the text-pool snapshot below so labels submitted via UE::DebugDraw::EnqueueLabel land in this frame's UE::DebugDraw::Text output.
		// DrainViaShaderText calls UE::DebugDraw::Text which feeds the text glyph pool that the snapshot at the bottom of this function consumes.
		::UE::DebugDraw::DrainLabelPool_OnEndFrame();

		// Drain UE::DebugDraw::Text submission stats. Reading and resetting at OnEndFrame gives a per-frame summary.
		if (GTextLogStats != 0)
		{
			const int32 Submitted = GTextStats.Submitted.exchange(0, std::memory_order_relaxed);
			const int32 SourceCulled = GTextStats.SourceCulled.exchange(0, std::memory_order_relaxed);
			const int32 DistanceCulled = GTextStats.DistanceCulled.exchange(0, std::memory_order_relaxed);
			const int32 FrustumCulled = GTextStats.FrustumCulled.exchange(0, std::memory_order_relaxed);
			const int32 Overflowed = GTextStats.Overflowed.exchange(0, std::memory_order_relaxed);
			const int32 GlyphsWritten = GTextStats.GlyphsWritten.exchange(0, std::memory_order_relaxed);
			if (Submitted > 0 || SourceCulled > 0 || DistanceCulled > 0 || FrustumCulled > 0 || GlyphsWritten > 0)
			{
				UE_LOGF(LogDebugDraw, Log, "DebugDraw.Text: submitted=%d src-culled=%d dist-culled=%d frustum-culled=%d overflowed=%d glyphs-written=%d",
					Submitted, SourceCulled, DistanceCulled, FrustumCulled, Overflowed, GlyphsWritten);
			}
		}
		else
		{
			// Even when logging is off, reset counters so they don't accumulate unboundedly.
			GTextStats.Submitted.store(0, std::memory_order_relaxed);
			GTextStats.SourceCulled.store(0, std::memory_order_relaxed);
			GTextStats.DistanceCulled.store(0, std::memory_order_relaxed);
			GTextStats.FrustumCulled.store(0, std::memory_order_relaxed);
			GTextStats.Overflowed.store(0, std::memory_order_relaxed);
			GTextStats.GlyphsWritten.store(0, std::memory_order_relaxed);
		}

		// Snapshot all pools and hand off to the render thread.
		// Empty frames intentionally do NOT enqueue (preserves last-known shapes for editor-world recording).
		TArray<FGpuLine> LineSnapshots[static_cast<int32>(EPoolTier::Count)];
		TArray<FGpuTriangle> TriangleSnapshots[static_cast<int32>(EPoolTier::Count)];
		TArray<FGpuTextGlyph> TextGlyphSnapshots[static_cast<int32>(EPoolTier::Count)];
		int32 TotalLineCount = 0;
		int32 TotalTriangleCount = 0;
		int32 TotalTextGlyphCount = 0;

		// Pass 1: per-tier overflow handling, auto-grow, snapshot, reset; collect this frame's peak demand across tiers for the auto-shrink decision below.
		int32 FrameMaxLineDemand = 0;
		int32 FrameMaxTriangleDemand = 0;
		int32 FrameMaxTextGlyphDemand = 0;
		bool bAnyLineGrew = false;
		bool bAnyTriangleGrew = false;
		bool bAnyTextGlyphGrew = false;

		for (int32 TierIdx = 0; TierIdx < static_cast<int32>(EPoolTier::Count); ++TierIdx)
		{
			FLinePool& LinePool = GetLinePool(static_cast<EPoolTier>(TierIdx));
			// Both ends of bOverflowed are relaxed: it's a one-way "did anyone overflow this frame" flag.
			// The actual data-write happens-before relationship is provided by the OnEndFrame GT-drain barrier (see threading contract in DebugDraw.h), not by this atomic.
			const bool bLineOverflow = LinePool.bOverflowed.exchange(0, std::memory_order_relaxed) != 0;
			// WriteCursor keeps advancing past Storage.Num() on overflow, so reading it here gives the actual demand (submissions attempted) including the dropped ones.
			const int32 LineDemand = LinePool.WriteCursor.load(std::memory_order_relaxed);
			if (bLineOverflow)
			{
				// Auto-grow: bump the CVar to the demand. The resize pass below picks this up and reallocates Storage before next frame starts submitting.
				// Capped at GMaxLinesClamp so a runaway pool can't grow unboundedly. Any user-set CVar value is preserved when it is already >= the demand.
				const int32 NewMaxLines = FMath::Clamp(LineDemand, GMaxLines, GMaxLinesClamp);
				UE_LOGF(LogDebugDraw, Warning, "%hs: line pool (tier %d) overflowed; demand %d, capacity %d. Auto-growing UE.DebugDraw.MaxLines to %d (next frame boundary).",
					__FUNCTION__, TierIdx, LineDemand, LinePool.Storage.Num(), NewMaxLines);
				GMaxLines = NewMaxLines;
				bAnyLineGrew = true;
			}
			FrameMaxLineDemand = FMath::Max(FrameMaxLineDemand, LineDemand);

			FTrianglePool& TrianglePool = GetTrianglePool(static_cast<EPoolTier>(TierIdx));
			const bool bTriangleOverflow = TrianglePool.bOverflowed.exchange(0, std::memory_order_relaxed) != 0;
			const int32 TriangleDemand = TrianglePool.WriteCursor.load(std::memory_order_relaxed);
			if (bTriangleOverflow)
			{
				const int32 NewMaxTriangles = FMath::Clamp(TriangleDemand, GMaxTriangles, GMaxTrianglesClamp);
				UE_LOGF(LogDebugDraw, Warning, "%hs: triangle pool (tier %d) overflowed; demand %d, capacity %d. Auto-growing UE.DebugDraw.MaxTriangles to %d (next frame boundary).",
					__FUNCTION__, TierIdx, TriangleDemand, TrianglePool.Storage.Num(), NewMaxTriangles);
				GMaxTriangles = NewMaxTriangles;
				bAnyTriangleGrew = true;
			}
			FrameMaxTriangleDemand = FMath::Max(FrameMaxTriangleDemand, TriangleDemand);

			FTextGlyphPool& TextGlyphPool = GetTextGlyphPool(static_cast<EPoolTier>(TierIdx));
			const bool bTextGlyphOverflow = TextGlyphPool.bOverflowed.exchange(0, std::memory_order_relaxed) != 0;
			const int32 TextGlyphDemand = TextGlyphPool.WriteCursor.load(std::memory_order_relaxed);
			if (bTextGlyphOverflow)
			{
				const int32 NewMaxTextGlyphs = FMath::Clamp(TextGlyphDemand, GMaxTextGlyphs, GMaxTextGlyphsClamp);
				UE_LOGF(LogDebugDraw, Warning, "%hs: text glyph pool (tier %d) overflowed; demand %d, capacity %d. Auto-growing UE.DebugDraw.Text.MaxGlyphs to %d (next frame boundary).",
					__FUNCTION__, TierIdx, TextGlyphDemand, TextGlyphPool.Storage.Num(), NewMaxTextGlyphs);
				GMaxTextGlyphs = NewMaxTextGlyphs;
				bAnyTextGlyphGrew = true;
			}
			FrameMaxTextGlyphDemand = FMath::Max(FrameMaxTextGlyphDemand, TextGlyphDemand);

			TotalLineCount += LinePool.Snapshot(LineSnapshots[TierIdx]);
			TotalTriangleCount += TrianglePool.Snapshot(TriangleSnapshots[TierIdx]);
			TotalTextGlyphCount += TextGlyphPool.Snapshot(TextGlyphSnapshots[TierIdx]);
			LinePool.Reset();
			TrianglePool.Reset();
			TextGlyphPool.Reset();
		}

		// Auto-shrink decision (process-wide).
		// Runs after Pass 1 so FrameMax*Demand reflects the peak across all tiers; runs before Pass 2 so any shrink lands in the same frame's resize.
		// Auto-grow on overflow keeps WriteCursor correct for steady-state demand (cumulative submissions per frame); auto-shrink reclaims memory after a transient spike subsides.
		if (GAutoShrink != 0)
		{
			const int32 LineFloor = FMath::Max(GMinPoolCount, GInitialMaxLines);
			const int32 TriangleFloor = FMath::Max(GMinPoolCount, GInitialMaxTriangles);
			const int32 TextGlyphFloor = FMath::Max(GMinPoolCount, GInitialMaxTextGlyphs);
			TickAutoShrink(GLineShrinkWindow, FrameMaxLineDemand, bAnyLineGrew, GMaxLines, LineFloor, TEXT("line"));
			TickAutoShrink(GTriangleShrinkWindow, FrameMaxTriangleDemand, bAnyTriangleGrew, GMaxTriangles, TriangleFloor, TEXT("triangle"));
			TickAutoShrink(GTextGlyphShrinkWindow, FrameMaxTextGlyphDemand, bAnyTextGlyphGrew, GMaxTextGlyphs, TextGlyphFloor, TEXT("text glyph"));
		}

		// Pass 2: resize each tier's Storage to the (possibly auto-grown / auto-shrunk) GMaxLines / GMaxTriangles.
		//
		// SetNumUninitialized reallocates Storage when the new capacity differs. The resize must run with no writers
		// in flight (otherwise a worker that already snapshotted the old Storage.GetData() pointer would UAF after
		// reallocation). Quiescence is provided structurally: this is OnEndFrame on the game thread, after the
		// task-graph drain. The submission threading contract (DebugDraw.h) requires submissions to complete within
		// the same frame's task graph.
		const int32 ClampedLines = FMath::Clamp(GMaxLines, GMinPoolCount, GMaxLinesClamp);
		const int32 ClampedTriangles = FMath::Clamp(GMaxTriangles, GMinPoolCount, GMaxTrianglesClamp);
		const int32 ClampedTextGlyphs = FMath::Clamp(GMaxTextGlyphs, GMinPoolCount, GMaxTextGlyphsClamp);
		for (int32 TierIdx = 0; TierIdx < static_cast<int32>(EPoolTier::Count); ++TierIdx)
		{
			FLinePool& LinePool = GetLinePool(static_cast<EPoolTier>(TierIdx));
			if (ClampedLines != LinePool.Storage.Num())
			{
				LinePool.Storage.SetNumUninitialized(ClampedLines);
				UE_LOGF(LogDebugDraw, Log, "%hs: line pool (tier %d) resized to %d.", __FUNCTION__, TierIdx, ClampedLines);
			}

			FTrianglePool& TrianglePool = GetTrianglePool(static_cast<EPoolTier>(TierIdx));
			if (ClampedTriangles != TrianglePool.Storage.Num())
			{
				TrianglePool.Storage.SetNumUninitialized(ClampedTriangles);
				UE_LOGF(LogDebugDraw, Log, "%hs: triangle pool (tier %d) resized to %d.", __FUNCTION__, TierIdx, ClampedTriangles);
			}

			FTextGlyphPool& TextGlyphPool = GetTextGlyphPool(static_cast<EPoolTier>(TierIdx));
			if (ClampedTextGlyphs != TextGlyphPool.Storage.Num())
			{
				TextGlyphPool.Storage.SetNumUninitialized(ClampedTextGlyphs);
				UE_LOGF(LogDebugDraw, Log, "%hs: text glyph pool (tier %d) resized to %d.", __FUNCTION__, TierIdx, ClampedTextGlyphs);
			}
		}

		// Edge-detect the data-to-empty transition so RT state matches what was submitted this frame.
		// Naive "skip if empty" leaves the previous frame's snapshots resident on the RT and they keep rendering even after the producer stops
		// (visible when shape producers stop submitting or the world / scene changes - shapes from the prior session ghost into the new one).
		// Naive "always handoff" wastes an enqueue every idle frame.
		// Track the last frame's has-data state and only enqueue while either the previous or current frame had data:
		//
		//   prev   curr   action
		//   data   data   handoff (normal)
		//   data   empty  handoff (clears RT - this is the bug fix)
		//   empty  empty  skip    (RT already empty, no-op)
		//   empty  data   handoff (normal)
		//
		// Process-global: pools are per-process (multi-PIE / standalone-server submissions all merge into the same six tiered pools),
		// so a single edge-detect bit accurately reflects the merged pool state.
		// If pools are ever split per-world, this state moves onto the per-world owner.
		static bool bHadDataLastFrame = false;
		const bool bHasDataThisFrame = (TotalLineCount > 0 || TotalTriangleCount > 0 || TotalTextGlyphCount > 0);

		// Published before the early-return so quiet frames show 0 instead of carrying the previous frame's value.
		TRACE_COUNTER_SET(DbgDraw_Module_LinesPerFrame, TotalLineCount);
		TRACE_COUNTER_SET(DbgDraw_Module_TrianglesPerFrame, TotalTriangleCount);
		TRACE_COUNTER_SET(DbgDraw_Module_TextGlyphsPerFrame, TotalTextGlyphCount);

		if (!bHasDataThisFrame && !bHadDataLastFrame)
		{
			return;
		}
		bHadDataLastFrame = bHasDataThisFrame;

		// Ship the bake-time FTextureRHIRef snapshot directly.
		// GPinnedAtlasPages was populated by the bake AFTER FontCache->UpdateCache() + FlushRenderingCommands, so the
		// RHI textures already contain our baked glyph pixels. The strong FTextureRHIRef refs keep those textures
		// alive for the module's lifetime, so even if Slate destroys its FSlateShaderResource wrappers under cooked-
		// build memory pressure (which would dangle a raw wrapper pointer cache), our cached RHI handles stay valid.
		// We deliberately do NOT call FontCache->GetAtlasPageResource(i) here - doing so would re-key against Slate's
		// CURRENT combined-index space, which can shift if pages are evicted, and the resulting binding would resolve
		// glyph records (carrying bake-time combined indices) against a different page - the "garbled glyphs that
		// look like other characters" symptom in cooked builds.
		TArray<FTextureRHIRef> AtlasPageTexturesSnapshot;
		if (TotalTextGlyphCount > 0)
		{
			AtlasPageTexturesSnapshot = GPinnedAtlasPages;
		}

		ENQUEUE_RENDER_COMMAND(DebugDrawHandoff)(
			[LineDataAOT = MoveTemp(LineSnapshots[static_cast<int32>(EPoolTier::AlwaysOnTop)]),
			LineDataOpaque = MoveTemp(LineSnapshots[static_cast<int32>(EPoolTier::WorldDepthOpaque)]),
			LineDataTransl = MoveTemp(LineSnapshots[static_cast<int32>(EPoolTier::WorldDepthTranslucent)]),
			TriDataAOT = MoveTemp(TriangleSnapshots[static_cast<int32>(EPoolTier::AlwaysOnTop)]),
			TriDataOpaque = MoveTemp(TriangleSnapshots[static_cast<int32>(EPoolTier::WorldDepthOpaque)]),
			TriDataTransl = MoveTemp(TriangleSnapshots[static_cast<int32>(EPoolTier::WorldDepthTranslucent)]),
			TextDataAOT = MoveTemp(TextGlyphSnapshots[static_cast<int32>(EPoolTier::AlwaysOnTop)]),
			TextDataOpaque = MoveTemp(TextGlyphSnapshots[static_cast<int32>(EPoolTier::WorldDepthOpaque)]),
			TextDataTransl = MoveTemp(TextGlyphSnapshots[static_cast<int32>(EPoolTier::WorldDepthTranslucent)]),
			AtlasPagesData = MoveTemp(AtlasPageTexturesSnapshot)](FRHICommandListImmediate&) mutable
			{
				FFrameData_RT& FrameData = GetFrameData_RT();
				FrameData.Lines[static_cast<int32>(EPoolTier::AlwaysOnTop)] = MoveTemp(LineDataAOT);
				FrameData.Lines[static_cast<int32>(EPoolTier::WorldDepthOpaque)] = MoveTemp(LineDataOpaque);
				FrameData.Lines[static_cast<int32>(EPoolTier::WorldDepthTranslucent)] = MoveTemp(LineDataTransl);
				FrameData.Triangles[static_cast<int32>(EPoolTier::AlwaysOnTop)] = MoveTemp(TriDataAOT);
				FrameData.Triangles[static_cast<int32>(EPoolTier::WorldDepthOpaque)] = MoveTemp(TriDataOpaque);
				FrameData.Triangles[static_cast<int32>(EPoolTier::WorldDepthTranslucent)] = MoveTemp(TriDataTransl);
				FrameData.TextGlyphs[static_cast<int32>(EPoolTier::AlwaysOnTop)] = MoveTemp(TextDataAOT);
				FrameData.TextGlyphs[static_cast<int32>(EPoolTier::WorldDepthOpaque)] = MoveTemp(TextDataOpaque);
				FrameData.TextGlyphs[static_cast<int32>(EPoolTier::WorldDepthTranslucent)] = MoveTemp(TextDataTransl);
				FrameData.TextAtlasPageTextures = MoveTemp(AtlasPagesData);
			});
	}
#endif // UE_DEBUG_RENDERING_ENABLED
}

//------------------------------------------------------------------------------------------
// FDebugDrawModule.
// Loaded at PostConfigInit so the IMPLEMENT_GLOBAL_SHADER declarations in DebugDrawViewExtension.cpp register
// their shader types before AreShaderTypesInitialized() is reached during engine bootstrap.
// The view extension itself can only be created at PostEngineInit (FSceneViewExtensions requires the rendering system to be up),
// so the StartupModule schedules it via the OnPostEngineInit delegate.

void FDebugDrawModule::StartupModule()
{
	using namespace UE::DebugDraw::Private;

#if UE_DEBUG_RENDERING_ENABLED
	LLM_SCOPE_BYTAG(DebugDraw);

	// Map the plugin Shaders/ dir for the view-extension global shaders (compiled only when the macro is on).
	if (const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("DebugDraw")))
	{
		const FString PluginShaderDir = FPaths::Combine(Plugin->GetBaseDir(), TEXT("Shaders"));
		AddShaderSourceDirectoryMapping(TEXT("/Plugin/DebugDraw"), PluginShaderDir);
	}

	// Non-rendering targets (dedicated server / -nullrhi / commandlet) can never present debug draws, so allocate nothing.
	// CanEverRender is settled during engine PreInit, well before this PostConfigInit module load, so it is final here.
	if (!FApp::CanEverRender())
	{
		UE_LOGF(LogDebugDraw, Log, "%hs: rendering disabled (CanEverRender == false); DebugDraw pools not allocated.", __FUNCTION__);
		return;
	}

	// Allocate pools + label pool and wire the per-frame drain synchronously so a Hot Reload re-runs them.
	// Snapshot of the configured starting allocation; auto-shrink will not drop below these.
	GInitialMaxLines = GMaxLines;
	GInitialMaxTriangles = GMaxTriangles;
	GInitialMaxTextGlyphs = GMaxTextGlyphs;

	for (int32 TierIdx = 0; TierIdx < static_cast<int32>(EPoolTier::Count); ++TierIdx)
	{
		GetLinePool(static_cast<EPoolTier>(TierIdx)).Init(GMaxLines);
		GetTrianglePool(static_cast<EPoolTier>(TierIdx)).Init(GMaxTriangles);
		GetTextGlyphPool(static_cast<EPoolTier>(TierIdx)).Init(GMaxTextGlyphs);
	}

	UE::DebugDraw::InitLabelPool();

	GPostEngineInitHandle = FCoreDelegates::GetOnPostEngineInit().AddStatic(&OnPostEngineInit);
	GEndFrameHandle = FCoreDelegates::OnEndFrame.AddStatic(&OnEndFrame);
#endif // UE_DEBUG_RENDERING_ENABLED
}

void FDebugDrawModule::ShutdownModule()
{
	using namespace UE::DebugDraw::Private;

#if UE_DEBUG_RENDERING_ENABLED
	// Mirror of the OnPostEngineInit setup; inert on non-rendering targets (default handles, null view extension, empty pools).
	FCoreDelegates::OnEndFrame.Remove(GEndFrameHandle);
	FCoreDelegates::GetOnPostEngineInit().Remove(GPostEngineInitHandle);

	UE::DebugDraw::ShutdownLabelPool();

	GDebugDrawViewExtension.Reset();

	// Clear the render-thread frame state on the RT itself before draining. GFrameData_RT is a process-global
	// static that outlives the module's ShutdownModule call; its TextAtlasPageTextures array holds FTextureRHIRef
	// copies of the same atlas pages GPinnedAtlasPages pins below. Without this enqueue, those refs survive past
	// the module's teardown and dangle once the RHI tears down at process exit. Lines / Triangles / TextGlyphs
	// arrays hold value types (no RHI refs) so we drop them too for memory hygiene, not safety.
	ENQUEUE_RENDER_COMMAND(DebugDrawShutdownClearFrameData)(
		[](FRHICommandListImmediate&)
		{
			FFrameData_RT& FrameData = GetFrameData_RT();
			FrameData.TextAtlasPageTextures.Empty();
			for (int32 TierIdx = 0; TierIdx < static_cast<int32>(EPoolTier::Count); ++TierIdx)
			{
				FrameData.Lines[TierIdx].Empty();
				FrameData.Triangles[TierIdx].Empty();
				FrameData.TextGlyphs[TierIdx].Empty();
			}
		});

	// Drain in-flight RDG / RHI work AND the clear we just enqueued, so when GPinnedAtlasPages.Empty() runs
	// below there are no surviving FRHITexture refs (in this module OR in GFrameData_RT) that could keep a
	// texture alive past the RHI teardown.
	FlushRenderingCommands();

	// Release the bake-time atlas-page pins so Slate's eviction can run normally during teardown.
	// The runtime hot path is no longer running at this point (engine shutdown order), so concurrent
	// readers of GPinnedAtlasPages cannot exist.
	GPinnedAtlasPages.Empty();
	GGlyphTableBaked.store(false, std::memory_order_release);

	// Touch UObjects only while UObject system is up and not mid-teardown.
	// FUObjectGlobals may have already run its destroy pass by the time ShutdownModule fires during
	// editor close: in that case the rooted objects have already been collected and RemoveFromRoot would
	// deref a half-destroyed UObject (crashes deep in UObjectBase::RemoveFromRoot's array lookup).
	// When exit is requested, the runtime objects we rooted are torn down by the standard UObject path;
	// clearing our pointers without touching the objects is the safe behavior.
	if (UObjectInitialized() && !IsEngineExitRequested())
	{
		if (GRuntimeBitmapFont)
		{
			GRuntimeBitmapFont->RemoveFromRoot();
		}
		if (GRuntimeBitmapFace)
		{
			GRuntimeBitmapFace->RemoveFromRoot();
		}
	}
	GRuntimeBitmapFont = nullptr;
	GRuntimeBitmapFace = nullptr;
#endif // UE_DEBUG_RENDERING_ENABLED
}
