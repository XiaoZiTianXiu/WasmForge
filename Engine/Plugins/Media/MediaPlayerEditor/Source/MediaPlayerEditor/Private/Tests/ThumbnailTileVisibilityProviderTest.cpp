// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Assets/MediaSequenceInfo.h"
#include "Assets/MediaTileSelection.h"
#include "Assets/MediaTileVisibility.h"
#include "CoreTypes.h"
#include "Math/UnrealMathUtility.h"
#include "MediaTexture.h"
#include "MediaTextureTracker.h"
#include "Misc/AutomationTest.h"
#include "Providers/ThumbnailTileVisibilityProvider.h"
#include "Shared/MediaSourceRenderer.h"
#include "StreamMediaSource.h"
#include "UObject/GarbageCollection.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace ThumbnailTileVisibilityTest
{
	using FProvider = UE::MediaPlayerEditor::FThumbnailTileVisibilityProvider;

	/**
	 * Target size these cases resolve against. Chosen for round mip numbers rather than to
	 * mirror production - UMediaSourceRenderer captures at a larger size, and the provider's
	 * behaviour is a pure function of the source/target ratio either way.
	 */
	static constexpr int32 ThumbnailPx = 256;

	/**
	 * Build sequence info for a tiled, mipped sequence.
	 *
	 * @param InDim          Mip-0 pixel dimensions.
	 * @param InNumMipLevels Mip count (1 means "no mip pyramid").
	 * @param InTileSize     Tile dimensions in pixels, or zero for a non-tiled sequence.
	 */
	static FMediaSequenceInfo MakeSequenceInfo(const FIntPoint& InDim, int32 InNumMipLevels,
		const FIntPoint& InTileSize = FIntPoint::ZeroValue)
	{
		FMediaSequenceInfo Info;
		Info.Name = TEXT("ThumbnailTestSeq");
		Info.Dim = InDim;
		Info.NumMipLevels = InNumMipLevels;
		Info.TilingDescription.TileSize = InTileSize;
		Info.TilingDescription.TileNum = (InTileSize.X > 0 && InTileSize.Y > 0)
			? FIntPoint(FMath::DivideAndRoundUp(InDim.X, InTileSize.X),
				FMath::DivideAndRoundUp(InDim.Y, InTileSize.Y))
			: FIntPoint(1, 1);
		Info.TilingDescription.TileBorderSize = 0;
		return Info;
	}

	/** Gather into a fresh request. */
	static FMediaTileVisibilityRequest Gather(const FMediaSequenceInfo& InInfo, int32 InThumbnailPx = ThumbnailPx)
	{
		FProvider Provider(FIntPoint(InThumbnailPx, InThumbnailPx));
		FMediaTileVisibilityRequest Request;
		Provider.GatherVisibleTiles(InInfo, Request);
		return Request;
	}

	/** The finest (numerically lowest) mip key in the request, or INDEX_NONE if it is empty. */
	static int32 FinestMipKey(const FMediaTileVisibilityRequest& InRequest)
	{
		int32 FinestMip = INDEX_NONE;
		for (const TPair<int32, FMediaTileSelection>& Pair : InRequest.VisibleTiles)
		{
			FinestMip = (FinestMip == INDEX_NONE) ? Pair.Key : FMath::Min(FinestMip, Pair.Key);
		}
		return FinestMip;
	}

	/** True when the request holds exactly the contiguous mip range InFinestMip..InCoarsestMip. */
	static bool CoversMipRange(const FMediaTileVisibilityRequest& InRequest, int32 InFinestMip,
		int32 InCoarsestMip)
	{
		if (InRequest.VisibleTiles.Num() != (InCoarsestMip - InFinestMip + 1))
		{
			return false;
		}
		for (int32 MipLevel = InFinestMip; MipLevel <= InCoarsestMip; ++MipLevel)
		{
			if (!InRequest.VisibleTiles.Contains(MipLevel))
			{
				return false;
			}
		}
		return true;
	}
}

/**
 * The mip must be resolved from the LARGER axis ratio. The thumbnail is drawn by
 * FCanvasTileItem, whose hardware LOD selection keys off the bigger screen-space
 * derivative; resolving on the smaller ratio (as an aspect-preserving viewport widget
 * correctly does) would request a mip finer than the one actually sampled and leave the
 * sampled mip unread - a black thumbnail. Regression guard for that specific swap.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FThumbnailTileVisibilityNonSquareMaxAxisTest,
	"System.Plugins.MediaPlayerEditor.ThumbnailTileVisibility.NonSquareUsesMaxAxisRatio",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FThumbnailTileVisibilityNonSquareMaxAxisTest::RunTest(const FString&)
{
	using namespace ThumbnailTileVisibilityTest;

	// 16384x4096 into 256x256: X ratio 64 (log2 = 6), Y ratio 16 (log2 = 4).
	const FMediaSequenceInfo Info = MakeSequenceInfo(FIntPoint(16384, 4096), 8, FIntPoint(512, 512));
	const FMediaTileVisibilityRequest Request = Gather(Info);

	TestEqual(TEXT("finest mip resolved from the max axis ratio (6), not the min (4)"),
		FinestMipKey(Request), 6);
	TestTrue(TEXT("mips 6..7 requested - the resolved mip plus the coarser tail"),
		CoversMipRange(Request, 6, 7));
	TestEqual(TEXT("upscale level matches the finest requested mip"), Request.MipLevelToUpscale, 6);

	return true;
}

/**
 * The axis ratio is rounded UP to a mip. Trilinear blends floor(LOD) with floor(LOD)+1, and only
 * mips finer than MipLevelToUpscale are synthesized, so rounding down would leave the coarser of
 * the two taps unread. Every other case in this file uses a power-of-two ratio, where ceil and
 * floor agree - this one is the only guard against that swap.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FThumbnailTileVisibilityFractionalRatioRoundsUpTest,
	"System.Plugins.MediaPlayerEditor.ThumbnailTileVisibility.FractionalRatioRoundsUpToCoarserMip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FThumbnailTileVisibilityFractionalRatioRoundsUpTest::RunTest(const FString&)
{
	using namespace ThumbnailTileVisibilityTest;

	// 12288x12288 into 256x256: ratio 48, log2 = 5.585. Rounding down would pick mip 5.
	const FMediaSequenceInfo Info = MakeSequenceInfo(FIntPoint(12288, 12288), 8, FIntPoint(512, 512));
	const FMediaTileVisibilityRequest Request = Gather(Info);

	TestEqual(TEXT("fractional log2 rounds up to mip 6"), FinestMipKey(Request), 6);
	TestEqual(TEXT("upscale level matches the finest requested mip"), Request.MipLevelToUpscale, 6);

	return true;
}

/**
 * MipLevelToUpscale must always equal the finest requested mip so the reader synthesizes every
 * mip below it. Without this the canvas can sample a mip nothing wrote.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FThumbnailTileVisibilityUpscaleMatchesMipTest,
	"System.Plugins.MediaPlayerEditor.ThumbnailTileVisibility.UpscaleLevelMatchesRequestedMip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FThumbnailTileVisibilityUpscaleMatchesMipTest::RunTest(const FString&)
{
	using namespace ThumbnailTileVisibilityTest;

	// Square 16384x16384 into 256x256: ratio 64 on both axes, log2 = 6.
	const FMediaSequenceInfo Info = MakeSequenceInfo(FIntPoint(16384, 16384), 8, FIntPoint(512, 512));
	const FMediaTileVisibilityRequest Request = Gather(Info);

	const int32 Mip = FinestMipKey(Request);
	TestEqual(TEXT("mip 6 resolved for a 64x downscale"), Mip, 6);
	TestEqual(TEXT("upscale level equals the finest requested mip"), Request.MipLevelToUpscale, Mip);

	return true;
}

/**
 * Every tile at each requested mip must be marked visible - the thumbnail shows the whole
 * frame, so a partial selection would render holes.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FThumbnailTileVisibilityAllTilesVisibleTest,
	"System.Plugins.MediaPlayerEditor.ThumbnailTileVisibility.AllTilesVisibleAtRequestedMip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FThumbnailTileVisibilityAllTilesVisibleTest::RunTest(const FString&)
{
	using namespace ThumbnailTileVisibilityTest;

	// 16384x8192, 128px tiles, into 2048x2048: X ratio 8 (log2 = 3), Y ratio 4.
	// Mip 3 is 2048x1024 => 16x8 tiles.
	const FMediaSequenceInfo Info = MakeSequenceInfo(FIntPoint(16384, 8192), 8, FIntPoint(128, 128));
	const FMediaTileVisibilityRequest Request = Gather(Info, /*InThumbnailPx=*/2048);

	const int32 Mip = FinestMipKey(Request);
	TestEqual(TEXT("mip 3 resolved"), Mip, 3);

	if (Mip != INDEX_NONE)
	{
		const FMediaTileSelection& Selection = Request.VisibleTiles[Mip];
		TestEqual(TEXT("selection dimensions match the mip's tile grid"),
			Selection.GetDimensions(), FIntPoint(16, 8));
		TestEqual(TEXT("every tile at the resolved mip is visible"),
			Selection.NumVisibleTiles(), 16 * 8);
	}

	TestTrue(TEXT("mips 3..7 requested - the resolved mip plus the coarser tail"),
		CoversMipRange(Request, 3, 7));
	for (const TPair<int32, FMediaTileSelection>& Pair : Request.VisibleTiles)
	{
		TestTrue(*FString::Printf(TEXT("every tile visible at mip %d"), Pair.Key),
			Pair.Value.NumVisibleTiles() == Pair.Value.GetDimensions().X * Pair.Value.GetDimensions().Y);
	}

	return true;
}

/**
 * A single-mip sequence has nothing coarser to fall back to, so mip 0 is the only correct
 * answer. FImgMediaLoader::HasMipsOrTilesEnabled() is false for such a sequence either way,
 * so this request is inert in production - the test pins that the provider degrades cleanly
 * rather than emitting a negative or out-of-range mip.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FThumbnailTileVisibilitySingleMipTest,
	"System.Plugins.MediaPlayerEditor.ThumbnailTileVisibility.SingleMipSequenceRequestsMipZero",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FThumbnailTileVisibilitySingleMipTest::RunTest(const FString&)
{
	using namespace ThumbnailTileVisibilityTest;

	// Non-mipped, non-tiled 16K sequence.
	const FMediaSequenceInfo Info = MakeSequenceInfo(FIntPoint(16384, 8192), 1);
	const FMediaTileVisibilityRequest Request = Gather(Info);

	TestEqual(TEXT("single mip requested"), Request.VisibleTiles.Num(), 1);
	TestEqual(TEXT("clamped to mip 0 - the only mip that exists"), FinestMipKey(Request), 0);
	TestEqual(TEXT("upscale level clamped to mip 0"), Request.MipLevelToUpscale, 0);

	if (Request.VisibleTiles.Contains(0))
	{
		TestEqual(TEXT("non-tiled sequence yields a 1x1 selection"),
			Request.VisibleTiles[0].GetDimensions(), FIntPoint(1, 1));
		TestTrue(TEXT("the single tile is visible"), Request.VisibleTiles[0].IsAnyVisible());
	}

	return true;
}

/** A source smaller than the thumbnail must not resolve to a negative mip. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FThumbnailTileVisibilitySourceSmallerThanThumbnailTest,
	"System.Plugins.MediaPlayerEditor.ThumbnailTileVisibility.SourceSmallerThanThumbnailRequestsMipZero",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FThumbnailTileVisibilitySourceSmallerThanThumbnailTest::RunTest(const FString&)
{
	using namespace ThumbnailTileVisibilityTest;

	// 128x128 into 256x256: the integer ratio rounds up to 1, so no downscale is needed.
	const FMediaSequenceInfo Info = MakeSequenceInfo(FIntPoint(128, 128), 4, FIntPoint(64, 64));
	const FMediaTileVisibilityRequest Request = Gather(Info);

	TestEqual(TEXT("mip 0 resolved when the source is already below thumbnail size"),
		FinestMipKey(Request), 0);
	TestTrue(TEXT("the whole pyramid is requested - nothing is coarser than mip 0 to synthesize"),
		CoversMipRange(Request, 0, 3));
	TestEqual(TEXT("upscale level is mip 0"), Request.MipLevelToUpscale, 0);

	return true;
}

/** The resolved mip must be clamped to the mips the asset actually has. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FThumbnailTileVisibilityMipClampTest,
	"System.Plugins.MediaPlayerEditor.ThumbnailTileVisibility.MipClampedToAvailableMipCount",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FThumbnailTileVisibilityMipClampTest::RunTest(const FString&)
{
	using namespace ThumbnailTileVisibilityTest;

	// Ratio 64 wants mip 6, but only mips 0..2 exist.
	const FMediaSequenceInfo Info = MakeSequenceInfo(FIntPoint(16384, 8192), 3, FIntPoint(512, 512));
	const FMediaTileVisibilityRequest Request = Gather(Info);

	TestEqual(TEXT("single mip requested - the tail above the clamp is empty"),
		Request.VisibleTiles.Num(), 1);
	TestEqual(TEXT("mip clamped to the coarsest available (2)"), FinestMipKey(Request), 2);
	TestEqual(TEXT("upscale level clamped to the same mip"), Request.MipLevelToUpscale, 2);

	return true;
}

/** Degenerate sequence info must produce no request at all rather than a bogus mip. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FThumbnailTileVisibilityInvalidSequenceTest,
	"System.Plugins.MediaPlayerEditor.ThumbnailTileVisibility.InvalidSequenceInfoEmitsNothing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FThumbnailTileVisibilityInvalidSequenceTest::RunTest(const FString&)
{
	using namespace ThumbnailTileVisibilityTest;

	const FMediaTileVisibilityRequest ZeroDim = Gather(MakeSequenceInfo(FIntPoint::ZeroValue, 8));
	TestEqual(TEXT("zero dimensions emit no tiles"), ZeroDim.VisibleTiles.Num(), 0);
	TestEqual(TEXT("zero dimensions leave upscale disabled"), ZeroDim.MipLevelToUpscale, -1);

	const FMediaTileVisibilityRequest ZeroMips = Gather(MakeSequenceInfo(FIntPoint(16384, 8192), 0));
	TestEqual(TEXT("zero mip count emits no tiles"), ZeroMips.VisibleTiles.Num(), 0);
	TestEqual(TEXT("zero mip count leaves upscale disabled"), ZeroMips.MipLevelToUpscale, -1);

	return true;
}

/**
 * A non-positive target size must be clamped by the constructor. Left unclamped it would
 * divide by zero when computing the axis ratios.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FThumbnailTileVisibilityTargetSizeClampTest,
	"System.Plugins.MediaPlayerEditor.ThumbnailTileVisibility.NonPositiveTargetSizeIsClamped",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FThumbnailTileVisibilityTargetSizeClampTest::RunTest(const FString&)
{
	using namespace ThumbnailTileVisibilityTest;

	FProvider Provider(FIntPoint(0, -8));
	const FMediaSequenceInfo Info = MakeSequenceInfo(FIntPoint(16384, 8192), 15, FIntPoint(512, 512));

	FMediaTileVisibilityRequest Request;
	Provider.GatherVisibleTiles(Info, Request);

	// Clamped to 1x1 px, so the ratio is the full dimension and the coarsest sane mip wins.
	TestEqual(TEXT("still yields exactly one mip"), Request.VisibleTiles.Num(), 1);
	const int32 Mip = FinestMipKey(Request);
	TestTrue(TEXT("mip is within the asset's mip range"), Mip >= 0 && Mip <= Info.NumMipLevels - 1);
	TestEqual(TEXT("upscale level still matches the finest requested mip"),
		Request.MipLevelToUpscale, Mip);

	return true;
}

/**
 * The resolver holds providers weakly and prunes on IsAlive() == false. This provider's
 * lifetime is owned by UMediaSourceRenderer's TSharedPtr, so it must always report alive.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FThumbnailTileVisibilityIsAliveTest,
	"System.Plugins.MediaPlayerEditor.ThumbnailTileVisibility.IsAliveIsAlwaysTrue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FThumbnailTileVisibilityIsAliveTest::RunTest(const FString&)
{
	using namespace ThumbnailTileVisibilityTest;

	FProvider Provider(FIntPoint(ThumbnailPx, ThumbnailPx));
	TestTrue(TEXT("provider reports alive - ownership is the consumer's TSharedPtr"),
		Provider.IsAlive());

	return true;
}

/**
 * UMediaSourceRenderer::RegisterTileVisibilityProvider() early-returns when a tracker object
 * is already registered, and relies on FMediaTextureTracker itself de-duplicating if that
 * guard is ever bypassed - Unregister's RemoveSwap only removes one match, so a duplicate
 * registration would leak an entry. Pins that invariant with the thumbnail provider shape.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FThumbnailTileVisibilityDuplicateRegistrationTest,
	"System.Plugins.MediaPlayerEditor.ThumbnailTileVisibility.DuplicateRegistrationYieldsSingleEntry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FThumbnailTileVisibilityDuplicateRegistrationTest::RunTest(const FString&)
{
	using namespace ThumbnailTileVisibilityTest;

	// Strong ref keeps the texture alive for the test; releasing on scope exit lets GC
	// collect it and leaves the singleton tracker clean for other tests.
	TStrongObjectPtr<UMediaTexture> Texture(NewObject<UMediaTexture>());

	FMediaTextureTracker& Tracker = FMediaTextureTracker::Get();
	const int32 BaselineTextureCount = Tracker.GetTextures().Num();

	TSharedPtr<FMediaTextureTrackerObject, ESPMode::ThreadSafe> Info =
		MakeShared<FMediaTextureTrackerObject, ESPMode::ThreadSafe>();
	Info->TileVisibilityProvider =
		MakeShared<FProvider, ESPMode::ThreadSafe>(FIntPoint(ThumbnailPx, ThumbnailPx));

	Tracker.RegisterTexture(Info, Texture.Get());
	Tracker.RegisterTexture(Info, Texture.Get());

	const TArray<TWeakPtr<FMediaTextureTrackerObject, ESPMode::ThreadSafe>>* Objects =
		Tracker.GetObjects(Texture.Get());
	TestNotNull(TEXT("GetObjects returns the registration"), Objects);
	if (Objects != nullptr)
	{
		TestEqual(TEXT("duplicate register produced a single entry"), Objects->Num(), 1);
	}

	// A single unregister must therefore fully detach it.
	Tracker.UnregisterTexture(Info, Texture.Get());
	TestTrue(TEXT("one unregister detaches the only entry"),
		Tracker.GetObjects(Texture.Get()) == nullptr);
	TestEqual(TEXT("baseline texture count restored - no entry leaked"),
		Tracker.GetTextures().Num(), BaselineTextureCount);

	return true;
}

/**
 * A UMediaSourceRenderer collected while still registered - a mid-session GC landing between
 * Open() and Close() - must leave nothing behind in FMediaTextureTracker. This is the half of
 * the "torn down mid-capture" scenario that cannot be checked by hand: the tracker exposes no
 * console command or stat, and at process exit a leaked entry is harmless anyway. Mid-session
 * it is not - the expired weak pointer and its MediaTextures element would persist for the
 * rest of the session.
 *
 * Failure signature without UMediaSourceRenderer::BeginDestroy(): the TWeakPtr in
 * MapTextureToObject expires on its own when the renderer's TSharedPtr dies, but only
 * UnregisterTexture() prunes the map entry and the MediaTextures element. So GetObjects()
 * would return a non-null array holding one expired weak pointer, and GetTextures() would stay
 * one above baseline permanently.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FThumbnailTileVisibilityRendererGCUnregistersTest,
	"System.Plugins.MediaPlayerEditor.ThumbnailTileVisibility.RendererGCUnregistersFromTracker",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FThumbnailTileVisibilityRendererGCUnregistersTest::RunTest(const FString&)
{
	FMediaTextureTracker& Tracker = FMediaTextureTracker::Get();
	const int32 BaselineTextureCount = Tracker.GetTextures().Num();

	// Synthesise the source rather than loading project content: UStreamMediaSource::Validate()
	// only requires "://", so the test stays independent of what happens to be mounted. The
	// address is RFC 5737 TEST-NET-1 and so is guaranteed unroutable - nothing is fetched, and
	// the collection below tears the player down within milliseconds.
	TStrongObjectPtr<UStreamMediaSource> Source(NewObject<UStreamMediaSource>(GetTransientPackage()));
	Source->StreamUrl = TEXT("http://192.0.2.1/none.mp4");

	TStrongObjectPtr<UMediaSourceRenderer> Renderer(NewObject<UMediaSourceRenderer>(GetTransientPackage()));

	// Hold the texture independently of the renderer so it outlives it and stays a legal
	// pointer to query the tracker with after the collection.
	TStrongObjectPtr<UMediaTexture> Texture(Renderer->Open(Source.Get()));

	// Deliberately never tick the renderer. Tick() is what eventually calls Close(), so leaving
	// it unticked pins it in the registered state with no timing race - which is exactly what
	// makes the equivalent manual test unreliable.
	if (!Texture.IsValid() || Tracker.GetObjects(Texture.Get()) == nullptr)
	{
		// Open() registers before OpenSourceWithOptions and calls Close() if no player factory
		// accepts the URL, which unregisters again. That is an environment outcome rather than
		// a defect, so do not fail - but stay loud, because a silent pass here would mean the
		// test verified nothing at all.
		AddWarning(TEXT("No media player factory accepted the test URL, so the registration "
			"path was not exercised. This run proves nothing about BeginDestroy()."));
		return true;
	}

	TestEqual(TEXT("tracker gained exactly one texture on Open"),
		Tracker.GetTextures().Num(), BaselineTextureCount + 1);

	// Drop the only reference while still registered, then collect: GC runs
	// ConditionalBeginDestroy -> BeginDestroy, which is where the unregister has to happen.
	Renderer.Reset();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

	TestTrue(TEXT("GetObjects returns nullptr after the registered renderer was collected"),
		Tracker.GetObjects(Texture.Get()) == nullptr);
	TestEqual(TEXT("baseline texture count restored - no stale tracker entry leaked"),
		Tracker.GetTextures().Num(), BaselineTextureCount);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
