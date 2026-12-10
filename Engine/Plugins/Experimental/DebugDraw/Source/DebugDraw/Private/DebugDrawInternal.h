// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "HAL/Platform.h"
#include "Math/Matrix.h"
#include "Math/Vector.h"
#include "Math/Vector2D.h"
#include "RHIFeatureLevel.h"
#include "RHIFwd.h"

#include <atomic>

struct FSdfGlyphFontAtlasData;
DECLARE_LOG_CATEGORY_EXTERN(LogDebugDraw, Log, All);

namespace UE::DebugDraw::Private
{
	/** Lowest feature level the DebugDraw shaders are compiled for; set by ShouldCompilePermutation on every DebugDraw shader type. */
	constexpr ERHIFeatureLevel::Type MinSupportedFeatureLevel = ERHIFeatureLevel::SM5;

	/**
	 * Whether the DebugDraw shaders exist for the given feature level.
	 * Must be checked before any global-shader-map fetch: a missing permutation asserts in FGlobalShaderMap::GetShader rather than returning null.
	 */
	FORCEINLINE bool AreShadersSupported(const ERHIFeatureLevel::Type FeatureLevel)
	{
		return FeatureLevel >= MinSupportedFeatureLevel;
	}

	/**
	 * GPU-side line record.
	 * Layout must match the HLSL struct in DebugDrawLine.usf.
	 * Tight-packed for StructuredBuffer access (32 bytes; 4-byte alignment is sufficient since StructuredBuffer access in HLSL has no element-alignment requirement, unlike cbuffer).
	 */
	struct FGpuLine
	{
		FVector3f Start;
		float Thickness; // World units (UE cm). 0 = hairline (1-pixel screen-space).
		FVector3f End;
		uint32 PackedColor; // R8G8B8A8
	};
	static_assert(sizeof(FGpuLine) == 32, "FGpuLine must be 32 bytes to match HLSL layout.");

	/**
	 * GPU-side filled triangle record.
	 * Layout must match the HLSL struct in DebugDrawTriangle.usf.
	 * 48 bytes = three FVector3f + color + 8 bytes padding.
	 * 4-byte alignment is sufficient for StructuredBuffer access; the 8-byte padding (Pad0/Pad1) only exists to keep the HLSL element stride at 48.
	 */
	struct FGpuTriangle
	{
		FVector3f V0;
		uint32 PackedColor; // R8G8B8A8, shared across the three verts.
		FVector3f V1;
		uint32 Pad0;
		FVector3f V2;
		uint32 Pad1;
	};
	static_assert(sizeof(FGpuTriangle) == 48, "FGpuTriangle must be 48 bytes to match HLSL layout.");

	/**
	 * Game-thread-accessible submission pool.
	 * Writer threads atomically reserve a slot via fetch_add; overflow drops the primitive and sets bOverflowed.
	 * Frame end snapshots the pool contents to the render thread and resets the cursor for the next frame.
	 *
	 * WriteCursor occupies its own cache line so concurrent fetch_add traffic on it does not invalidate adjacent state.
	 * bOverflowed sits on the same line as WriteCursor: it is only written on the rare over-cap path, so adjacency does not
	 * create real false sharing, and grouping them onto one line reclaims a full cache-line slot of padding vs the prior
	 * two-line layout. Storage's TArray header sits on the next line(s) under the natural class layout.
	 * std::atomic<int32> is used for bOverflowed instead of std::atomic<bool> for guaranteed lock-free behavior on all
	 * targets and explicit overflow signaling.
	 */
	struct FLinePool
	{
		TArray<FGpuLine> Storage;
		alignas(PLATFORM_CACHE_LINE_SIZE) std::atomic<int32> WriteCursor{ 0 };
		std::atomic<int32> bOverflowed{ 0 };

		void Init(int32 MaxLines);
		void Reset();
		int32 Snapshot(TArray<FGpuLine>& OutLines);
	};

	/**
	 * Pool selector.
	 * Three pools per primitive type let each tier own its render state:
	 *   AlwaysOnTop                : no depth attachment, CF_Always, no depth write.
	 *   WorldDepthOpaque (alpha=255): depth test + depth write. Inter-primitive occlusion.
	 *   WorldDepthTranslucent       : depth test only, no write. Stacks via alpha blend over opaque debug primitives and world geometry.
	 *
	 * Routing at submission: EDepthTest::AlwaysOnTop -> AlwaysOnTop.
	 * Otherwise, alpha decides opaque vs translucent.
	 */
	enum class EPoolTier : uint8
	{
		AlwaysOnTop = 0,
		WorldDepthOpaque = 1,
		WorldDepthTranslucent = 2,
		Count = 3,
	};

	FLinePool& GetLinePool(EPoolTier Tier);

	/**
	 * Game-thread-accessible triangle submission pool.
	 * Parallel to FLinePool but for the alpha-blended triangle pass.
	 * Same WriteCursor / bOverflowed layout as FLinePool: WriteCursor anchors a cache line, bOverflowed shares it.
	 */
	struct FTrianglePool
	{
		TArray<FGpuTriangle> Storage;
		alignas(PLATFORM_CACHE_LINE_SIZE) std::atomic<int32> WriteCursor{ 0 };
		std::atomic<int32> bOverflowed{ 0 };

		void Init(int32 MaxTriangles);
		void Reset();
		int32 Snapshot(TArray<FGpuTriangle>& OutTriangles);
	};

	FTrianglePool& GetTrianglePool(EPoolTier Tier);

	/**
	 * GPU-side text glyph record. One per instance. Layout must match the HLSL struct in DebugDrawText.usf.
	 * AtlasPage is CPU-only; per-page draws bind a single atlas texture so the GPU does not need it.
	 * PackedShadowColor alpha == 0 disables the second atlas sample (shadow composite collapses to a single-sample main glyph).
	 */
	struct FGpuTextGlyph
	{
		FVector3f AnchorWorld;
		uint32 PackedColor;
		FVector2f ScreenOffsetPx;
		FVector2f ScreenSizePx;
		FVector2f UvMin;
		FVector2f UvMax;
		uint32 PackedShadowColor; // R8G8B8A8; alpha 0 disables the shadow composite.
		uint8 AtlasPage;
		uint8 Pad0;
		uint16 Pad1;
	};
	static_assert(sizeof(FGpuTextGlyph) == 56, "FGpuTextGlyph must be 56 bytes to match HLSL layout.");

	/**
	 * Game-thread text glyph submission pool. Parallel to FLinePool / FTrianglePool. One fetch_add(NumGlyphs) per string
	 * (not per glyph) so an N-glyph string costs 1 atomic, not N.
	 */
	struct FTextGlyphPool
	{
		TArray<FGpuTextGlyph> Storage;
		alignas(PLATFORM_CACHE_LINE_SIZE) std::atomic<int32> WriteCursor{ 0 };
		std::atomic<int32> bOverflowed{ 0 };

		void Init(int32 MaxGlyphs);
		void Reset();
		int32 Snapshot(TArray<FGpuTextGlyph>& OutGlyphs);
	};

	FTextGlyphPool& GetTextGlyphPool(EPoolTier Tier);

	/**
	 * Render-thread frame data handed off from the game thread at OnEndFrame. Lines / Triangles / TextGlyphs are indexed by EPoolTier.
	 *
	 * TextAtlasPageTextures holds bake-time FTextureRHIRef handles keyed by the combined atlas-page index in FGpuTextGlyph::AtlasPage.
	 * Shipping the RHI handles (instead of FSlateShaderResource* wrappers or re-fetching via GetAtlasPageResource) survives:
	 *   - Slate's combined-index shifts after bake (cooked-build atlas-page eviction).
	 *   - Slate destroying its FSlateShaderResource wrappers under memory pressure.
	 * The bake calls FontCache->UpdateCache() + FlushRenderingCommands before snapshotting GPinnedAtlasPages.
	 */
	struct FFrameData_RT
	{
		TArray<FGpuLine> Lines[(int32)EPoolTier::Count];
		TArray<FGpuTriangle> Triangles[(int32)EPoolTier::Count];
		TArray<FGpuTextGlyph> TextGlyphs[(int32)EPoolTier::Count];
		TArray<FTextureRHIRef> TextAtlasPageTextures;
	};

	/** Access the current render-thread frame data (set by the OnEndFrame handoff). */
	FFrameData_RT& GetFrameData_RT();

	/**
	 * Cached primary-view state snapshot for the game-thread frustum cull (Text() / FLabelPool).
	 * Double-buffered: two slots + a release/acquire std::atomic<int32> index (std::atomic<FMatrix44f> isn't lock-free at 64 B).
	 * Tear-free; one-frame lag absorbed by the 10% NDC margin.
	 */
	void PublishViewProj_RT(const FMatrix44f& NewMatrix, const FVector3f& NewViewOrigin, int32 ActiveViewCount);
	FMatrix44f ReadViewProj_GT();
	FVector3f ReadViewOrigin_GT();
	int32 ReadActiveViewCount_GT();

	/** Returns the current value of UE.DebugDraw.Text.WdTrSortThreshold. */
	int32 GetTextWdTrSortThreshold();

	/**
	 * Module-private bitmap glyph table baked at OnPostEngineInit. Indexed by TCHAR for codepoints < 128; out-of-range
	 * codepoints substitute the placeholder at GetGlyphTableEntry(TEXT('?')). The table is immutable post-bake;
	 * concurrent reads from any thread are race-free. Atlas pages stay alive via FTextureRHIRef pins in GetPinnedAtlasPages().
	 */
	constexpr int32 GlyphTableSize = 128;
	const FSdfGlyphFontAtlasData& GetGlyphTableEntry(TCHAR Codepoint);
	bool IsGlyphTableBaked();
	TConstArrayView<FTextureRHIRef> GetPinnedAtlasPages();

	/**
	 * Returns (Cos, Sin) of (2*PI / Segments) * i for i in [0, Segments].
	 * The returned view has Segments + 1 entries with Values[Segments] aliased bit-exactly to Values[0],
	 * letting ring-mesh callers index Values[i + 1] for the closing edge without wraparound modulo or fp drift.
	 *
	 * Thread-safe; built lazily on first request and cached for the lifetime of the process.
	 * Replaces per-iteration FMath::SinCos in shape decompositions (Cylinder, Sphere, Capsule, Cone, Circle, etc.).
	 * Hot enough on cylinder-heavy debug scenes that the local Sin/Cos call dominated CPU time before this cache.
	 *
	 * Caller must pass Segments >= 1.
	 */
	TConstArrayView<FVector2f> GetUnitCircleTable(int32 Segments);
}
